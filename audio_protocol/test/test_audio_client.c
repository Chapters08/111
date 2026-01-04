#include "../include/audio_protocol.h"
#include "../include/audio_common.h"
#include <stdio.h>
#include <signal.h>
#include <string.h>
#include <unistd.h>

static volatile bool g_running = true;

void signal_handler(int sig) {
    AUDIO_INFO("收到信号 %d，正在退出...", sig);
    g_running = false;
}

void on_audio_received(void *user_data, const audio_packet_t *packet) {
    printf("收到音频数据: 采样率=%d, 时长=%dms, 时间戳=%u, 大小=%zu\n",
           packet->sample_rate, packet->frame_duration_ms,
           packet->timestamp, packet->payload_size);
}

void on_json_message(void *user_data, const char *json_message) {
    printf("收到JSON消息: %s\n", json_message);
}

void on_protocol_event(void *user_data, const char *event_name, const char *event_data) {
    printf("协议事件: %s", event_name);
    if (event_data) {
        printf(" - %s", event_data);
    }
    printf("\n");
}

// 模拟音频数据生成
void generate_test_audio(audio_packet_t *packet, int counter) {
    static uint32_t timestamp = 0;
    
    packet->sample_rate = 16000;
    packet->frame_duration_ms = 60;
    packet->timestamp = timestamp;
    timestamp += 60;
    
    // 生成一些测试数据（静音帧）
    packet->payload_size = 480; // OPUS 20ms帧在16kHz采样率下的大小
    packet->payload = malloc(packet->payload_size);
    memset(packet->payload, 0, packet->payload_size);
    
    // 设置一些测试数据
    if (packet->payload_size >= 2) {
        packet->payload[0] = 0xF8; // OPUS静音帧头
        packet->payload[1] = 0xFF;
    }
}

int test_mqtt_protocol(void) {
    AUDIO_INFO("测试MQTT+UDP协议...");
    
    // 基础配置
    audio_protocol_config_t base_config = {
        .protocol_type = PROTOCOL_MQTT_UDP,
        .device_id = "test_device_001",
        .audio_sample_rate = 16000,
        .audio_channels = 1,
        .frame_duration_ms = 60,
        .on_audio_received = on_audio_received,
        .on_json_message = on_json_message,
        .on_event = on_protocol_event,
        .user_data = NULL
    };
    
    // MQTT配置
    mqtt_config_t mqtt_config = {
        .endpoint = "broker.hivemq.com:1883",
        .client_id = "audio_client_001",
        .username = "",
        .password = "",
        .publish_topic = "audio/test/client1",
        .keepalive_interval = 90
    };
    
    // 创建协议实例
    audio_protocol_t *protocol = audio_protocol_create_mqtt_udp(&base_config, &mqtt_config);
    if (!protocol) {
        AUDIO_ERROR("创建协议实例失败");
        return -1;
    }
    
    // 启动协议
    if (!audio_protocol_start(protocol)) {
        AUDIO_ERROR("启动协议失败");
        audio_protocol_destroy(protocol);
        return -1;
    }
    
    // 打开音频通道
    AUDIO_INFO("打开音频通道...");
    if (!audio_protocol_open_audio_channel(protocol)) {
        AUDIO_ERROR("打开音频通道失败: %s", audio_protocol_get_last_error(protocol));
        audio_protocol_stop(protocol);
        audio_protocol_destroy(protocol);
        return -1;
    }
    
    AUDIO_INFO("音频通道已打开，会话ID: %s", audio_protocol_get_session_id(protocol));
    
    // 主循环
    int counter = 0;
    while (g_running && counter < 100) { // 发送100个测试包
        // 处理事件
        audio_protocol_poll(protocol, 100);
        
        // 每500ms发送一个音频包
        static audio_timestamp_t last_send_time = 0;
        audio_timestamp_t now = audio_get_timestamp_ms();
        
        if (now - last_send_time >= 500) {
            // 生成测试音频数据
            audio_packet_t packet;
            generate_test_audio(&packet, counter);
            
            // 发送音频数据
            if (audio_protocol_send_audio(protocol, &packet)) {
                AUDIO_DEBUG("发送音频包 %d 成功", counter);
            } else {
                AUDIO_WARN("发送音频包 %d 失败: %s", 
                          counter, audio_protocol_get_last_error(protocol));
            }
            
            // 清理
            free(packet.payload);
            
            last_send_time = now;
            counter++;
        }
        
        // 每5秒发送一个控制消息
        static audio_timestamp_t last_control_time = 0;
        if (now - last_control_time >= 5000) {
            char json_msg[256];
            snprintf(json_msg, sizeof(json_msg),
                    "{\"type\":\"heartbeat\",\"count\":%d,\"time\":%llu}",
                    counter, (unsigned long long)now);
            
            if (audio_protocol_send_json(protocol, json_msg)) {
                AUDIO_DEBUG("发送控制消息: %s", json_msg);
            }
            
            last_control_time = now;
        }
        
        audio_sleep_ms(10);
    }
    
    // 关闭音频通道
    AUDIO_INFO("关闭音频通道...");
    audio_protocol_close_audio_channel(protocol);
    
    // 停止协议
    audio_protocol_stop(protocol);
    
    // 销毁协议实例
    audio_protocol_destroy(protocol);
    
    AUDIO_INFO("MQTT协议测试完成");
    return 0;
}

int test_websocket_protocol(void) {
    AUDIO_INFO("测试WebSocket协议...");
    
    // 基础配置
    audio_protocol_config_t base_config = {
        .protocol_type = PROTOCOL_WEBSOCKET,
        .device_id = "test_device_002",
        .audio_sample_rate = 16000,
        .audio_channels = 1,
        .frame_duration_ms = 60,
        .on_audio_received = on_audio_received,
        .on_json_message = on_json_message,
        .on_event = on_protocol_event,
        .user_data = NULL
    };
    
    // WebSocket配置（这里用wss://echo.websocket.org做测试）
    websocket_config_t ws_config = {
        .url = "wss://echo.websocket.org",
        .token = "",
        .version = 1
    };
    
    audio_protocol_t *protocol = audio_protocol_create(&base_config, NULL, &ws_config);
    if (!protocol) {
        AUDIO_ERROR("创建WebSocket协议实例失败");
        return -1;
    }
    
    // 注意：echo.websocket.org不支持音频协议，这里只是测试连接
    if (!audio_protocol_start(protocol)) {
        AUDIO_ERROR("启动WebSocket协议失败");
        audio_protocol_destroy(protocol);
        return -1;
    }
    
    AUDIO_INFO("WebSocket连接成功，等待5秒...");
    
    // 等待5秒
    for (int i = 0; i < 50 && g_running; i++) {
        audio_protocol_poll(protocol, 100);
        audio_sleep_ms(100);
    }
    
    // 停止协议
    audio_protocol_stop(protocol);
    audio_protocol_destroy(protocol);
    
    AUDIO_INFO("WebSocket协议测试完成");
    return 0;
}

int main(int argc, char *argv[]) {
    // 设置信号处理
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);
    
    // 设置日志级别
    audio_log_set_level(LOG_LEVEL_DEBUG);
    
    AUDIO_INFO("音频协议测试程序启动");
    AUDIO_INFO("版本: %s", audio_get_version_string());
    
    int result = 0;
    
    // 测试MQTT协议
    result = test_mqtt_protocol();
    if (result != 0) {
        AUDIO_ERROR("MQTT协议测试失败");
    }
    
    // 测试WebSocket协议
    if (g_running) {
        result = test_websocket_protocol();
        if (result != 0) {
            AUDIO_ERROR("WebSocket协议测试失败");
        }
    }
    
    AUDIO_INFO("测试程序退出");
    return result;
}