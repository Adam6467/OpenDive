#pragma once
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct VdBuffer {
    unsigned char* data;
    size_t len;
    int orig_w;
    int orig_h;
} VdBuffer;
typedef int  (*VdCaptureFn)(int max_width, int quality, VdBuffer* out_buf);
typedef void (*VdFreeBufFn)(unsigned char* data, size_t len);
typedef void (*VdExecActionFn)(const char* action_json, int orig_w, int orig_h, char* out_msg, size_t out_cap);
typedef struct VdNativeCallbacks {
    VdCaptureFn    capture_jpeg;
    VdFreeBufFn    free_buf;
    VdExecActionFn exec_action;
} VdNativeCallbacks;
void  vd_free_string(char* ptr);
int   vd_init(VdNativeCallbacks cb);
char* vd_get_config_json(void);
int   vd_set_config_json(const char* patch_json);
char* vd_get_state_json(void);
int   vd_run_task(const char* prompt, const char* source);
void  vd_stop_task(void);
void  vd_clear_logs(void);
int   vd_decide_permission(const char* perm_id, int allow);
char* vd_regen_pin(void);
void  vd_revoke_sessions(void);
char* vd_test_api(const char* override_json);
char* vd_get_qr_matrix_json(void);
#ifdef __cplusplus
}
#endif