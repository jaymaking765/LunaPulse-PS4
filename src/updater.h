#ifndef LUNAPULSE_UPDATER_H
#define LUNAPULSE_UPDATER_H

typedef enum {
    LP_UPDATE_IDLE = 0,
    LP_UPDATE_CHECKING,
    LP_UPDATE_CURRENT,
    LP_UPDATE_AVAILABLE,
    LP_UPDATE_ERROR,
    LP_UPDATE_NEEDS_REPLACE_CONFIRMATION,
    LP_UPDATE_INSTALLING,
    LP_UPDATE_INSTALLED
} LpUpdateState;

typedef struct {
    LpUpdateState state;
    int progress_percent;
    int error_code;
    unsigned int package_size;
    char release_name[96];
    char release_tag[32];
    char release_commit[48];
    char release_notes[384];
    char download_url[256];
} LpUpdateSnapshot;

int lp_updater_init(void);
void lp_updater_check_async(void);
void lp_updater_start_install(int confirm_replace);
void lp_updater_get_snapshot(LpUpdateSnapshot *snapshot);
int lp_updater_should_exit(void);
void lp_updater_shutdown(void);

#endif
