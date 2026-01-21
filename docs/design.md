dep_tree - 动态库依赖树追踪工具
回调/事件接口设计
核心思想
┌─────────────────────────────────────────────────────────────────┐
│  LD_AUDIT 事件                                                   │
│  la_objopen() / la_objsearch() / la_activity()                  │
└─────────────────────────────────────────────────────────────────┘
                              │
                              ▼
┌─────────────────────────────────────────────────────────────────┐
│  事件分发器 (Event Dispatcher)                                   │
│                                                                  │
│  dep_event_t event = { .type = EVENT_LIB_LOADED, ... };         │
│  dispatch_event(&event);                                         │
└─────────────────────────────────────────────────────────────────┘
                              │
              ┌───────────────┼───────────────┐
              ▼               ▼               ▼
┌────────────────┐ ┌────────────────┐ ┌────────────────┐
│ 实时输出后端   │ │ 收集器后端     │ │ 自定义回调     │
│ (Streaming)    │ │ (Collector)    │ │ (Custom)       │
│                │ │                │ │                │
│ 立即输出到     │ │ 收集所有事件   │ │ 用户提供的     │
│ stdout/pipe    │ │ 最后格式化输出 │ │ 回调函数       │
└────────────────┘ └────────────────┘ └────────────────┘
事件类型
typedef enum {
    EVENT_START,           // 追踪开始
    EVENT_LIB_SEARCH,      // 搜索库
    EVENT_LIB_LOADED,      // 库加载完成
    EVENT_LIB_CLOSED,      // 库卸载
    EVENT_PHASE_CHANGE,    // 阶段变化 (INIT→START→MAIN)
    EVENT_END              // 追踪结束
} dep_event_type_t;
事件结构
typedef struct {
    dep_event_type_t type;
    uint64_t timestamp_us;       // 微秒时间戳
    
    union {
        struct {  // EVENT_LIB_LOADED
            const char *name;
            const char *path;
            void *load_address;
            uint32_t search_type;  // LA_SER_*
            uint32_t phase;        // INIT/START/MAIN
        } lib;
        
        struct {  // EVENT_PHASE_CHANGE
            uint32_t old_phase;
            uint32_t new_phase;
        } phase;
    } data;
} dep_event_t;
回调接口
// 事件回调函数类型
typedef void (*dep_event_callback_t)(const dep_event_t *event, void *user_data);
// 配置结构
typedef struct {
    dep_event_callback_t callback;  // 回调函数
    void *user_data;                // 用户数据
    int streaming;                  // 是否实时输出
} dep_config_t;
// 预定义回调
void dep_callback_print_text(const dep_event_t *event, void *data);  // 实时文本
void dep_callback_print_json(const dep_event_t *event, void *data);  // 实时 JSON
void dep_callback_collect(const dep_event_t *event, void *data);     // 收集到列表
使用示例
// 模式1: 实时输出 (Streaming)
dep_config_t config = {
    .callback = dep_callback_print_json,
    .streaming = 1
};
dep_trace(&config, "/bin/ls", argv);
// 每次库加载立即输出: {"type":"lib_loaded","name":"libc.so.6",...}\n
// 模式2: 批量输出 (Batch)
dep_collector_t collector = {0};
dep_config_t config = {
    .callback = dep_callback_collect,
    .user_data = &collector,
    .streaming = 0
};
dep_trace(&config, "/bin/ls", argv);
// 追踪结束后
dep_output_json(&collector, stdout);  // 输出完整 JSON
dep_output_tree(&collector, stdout);  // 输出树状结构
// 模式3: 自定义回调 (外部程序)
void my_callback(const dep_event_t *event, void *data) {
    WebSocket *ws = data;
    ws_send_json(ws, event);  // 发送到 WebSocket
}
dep_config_t config = {
    .callback = my_callback,
    .user_data = websocket
};
命令行映射
# 实时流式输出 (默认)
./dep_tree --stream /bin/ls
# 输出: {"type":"lib_loaded",...}\n (每行一个事件)
# 批量格式化输出
./dep_tree --batch --format=json /bin/ls
# 输出: 完整 JSON 对象
# 管道到外部程序
./dep_tree --stream /bin/ls | my_visualizer
文件结构
/home/admin/git/bpftrace/dep_tree/
├── dep_tree.h       # 公共接口/回调定义
├── audit_lib.c      # LD_AUDIT 审计库
├── event.c          # 事件分发
├── output_text.c    # 文本输出回调
├── output_json.c    # JSON 输出回调  
├── collector.c      # 收集器回调
├── main.c           # 主程序
└── Makefile