#pragma once

#include "apps/app_base.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    void (*on_state)(int state);
    void (*on_status)(const char *text);
    void (*on_user_text)(const char *text);
    void (*on_ai_text)(const char *text);
    void (*on_volume)(unsigned vol);
} xiaozhi_ui_delegate_t;

void xiaozhi_app_init(void);
void xiaozhi_app_start(void);
void xiaozhi_app_stop(void);
bool xiaozhi_app_prepare_stop(void);
void xiaozhi_app_set_ui_delegate(const xiaozhi_ui_delegate_t *delegate);
// Idempotent user request: connect if needed, then listen once hello/audio are
// ready. Only the control task touches the protocol and microphone.
void xiaozhi_app_request_conversation(void);
void xiaozhi_app_on_key(uint8_t btn, app_btn_event_t event, uint16_t mv);

extern const passport_app_t g_xiaozhi_app;

#ifdef __cplusplus
}
#endif
