/*
 * kestrel-gnd's UI as a library, for a receiver whose radio, decoder, screen
 * and buttons belong to another program: the DJI Goggles 3's TinkerGlass mod
 * (cmake/goggles.cmake). The HUD, the menus, the idle screen and the pages are
 * the AR9311 receivers', with the same settings file.
 *
 * The program tells the library what the radio knows and what its own
 * settings are; the library draws, and asks for what the pilot picks. Every
 * call but kg_goggles_msp() and kg_goggles_picture() is made from one thread,
 * and so are the callbacks, from within them, but for the layer's two. C, so either side builds alone.
 */
#ifndef KESTREL_APP_GOGGLES_H
#define KESTREL_APP_GOGGLES_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KG_GOGGLES_API 7   /* counts the changes of what is below */

enum { KG_KEY_UP, KG_KEY_DOWN, KG_KEY_LEFT, KG_KEY_RIGHT, KG_KEY_ENTER, KG_KEY_BACK };

enum {
    KG_TONE_CLICK, KG_TONE_STARTUP, KG_TONE_PAIRING, KG_TONE_LOW_BATTERY, KG_TONE_CRITICAL_BATTERY, KG_TONE_FAILURE,
};

/* What the pilot asks for that is no setting of the air unit (that is `air`), with its value */
enum {
    KG_ASK_EXIT,           /* end this receiver */
    KG_ASK_BIND,           /* open the pairing window */
    KG_ASK_BIND_CANCEL,    /* close it */
    KG_ASK_RECORD,         /* start or stop a recording */
    KG_ASK_CHANNEL,        /* MHz, the link moves there and stays; 0: AUTO, -1: AUTO with hopping */
    KG_ASK_SEARCH,         /* look for the air unit on every channel */
    KG_ASK_BANDWIDTH,      /* MHz at most, 0: no cap */
    KG_ASK_MAX_MCS,        /* -1: none */
    KG_ASK_LINK_PROFILE,   /* KG_PROFILE_* */
    KG_ASK_REFRESH_SYNC,   /* 0 OFF, 1 LEAD */
    KG_ASK_FCC_POWER,      /* 0, 1: the radio loads it when it starts anew */
    KG_ASK_PICTURE_SIZE,   /* percent: the screen takes it when it starts anew */
};
enum { KG_PROFILE_STEADY, KG_PROFILE_BALANCED, KG_PROFILE_BITRATE };

typedef struct { int x, y, width, height; } kg_rect;

typedef struct {
    const char *assets;    /* what tools/goggles_assets.py packed */
    const char *settings;  /* the settings file, made when a setting is first kept */
    int width, height;     /* the UI's pixels: the screen's, or fewer under Picture Size */
    int picture_size;      /* percent, as the screen was opened with */
    const char *recordings;   /* where they go, for DVR > Folder */
    const int *channels;   /* the channels the radio has, MHz */
    int channel_count;
    const int *mcs;        /* what Max MCS may be, as Open8030 names them, -1: none */
    int mcs_count;
    int screen_hz;         /* the panel's refresh */
    const char *configurator; /* a folder in RAM where the fpvOS Companion's changes come in (ui/remote_config.hpp), NULL: none */
    int restarted;         /* not the first of this session: no start-up tone */
    void *ctx;
    /* What changed of the picture: straight-alpha ARGB, width x height, until the next call into the library */
    void (*present)(void *ctx, const uint32_t *argb, const kg_rect *changed, int n);
    /* A setting of the air unit's: the sky command and its value */
    void (*air)(void *ctx, uint8_t command, int32_t value);
    void (*video_mode)(void *ctx, int width, int height, int fps);
    void (*ask)(void *ctx, int what, int value);
    void (*tone)(void *ctx, int tone);
    /* AR (HUD > AR Games) draws the whole layer itself, a picture for each of the video's: the next buffer of the layer to draw in,
     * width x height without gaps, and its number from 0 to 2, each number always the same buffer; -1: none now. Then, when it is
     * to be seen from the next refresh on, `layer_show` with it. From a thread of the library's, never while present() runs; after
     * one of them the next present() is of the whole picture. NULL: no AR. */
    int (*layer_begin)(void *ctx, uint32_t **argb);
    void (*layer_show)(void *ctx, int buffer);
} kg_goggles_config;

/* The radio link, some times a second */
typedef struct {
    int      up;           /* an air unit is linked */
    int      searching;
    int      channel_mhz, channel_auto, channel_hop;
    int      width_mhz;    /* 5, 10, 20, 40; 0: not known */
    int      mcs;          /* as Open8030 names it, -1..13; -99: not known */
    float    snr_db;       /* below 0: not known */
    int      video_kbps, link_kbps;   /* received; what the link carries at its rate */
    uint32_t lost;         /* pictures that never came */
    int      latency_ms;   /* capture to the screen, -1: not known */
    int      video_width, video_height, video_fps;   /* of the pictures coming, 0: none yet */
    uint64_t video_us;     /* CLOCK_MONOTONIC of the last picture shown, 0: none */
    float    camera_fps, screen_hz;   /* as measured, 0: not known */
    int      sync_holds;   /* the camera is held in step with the screen */
    /* The pairing window: 0 shut, 1 open, 2 bound, 3 nothing found (gnd::BindState) */
    int      bind, bind_seconds;
    uint32_t peer;         /* the air unit bound */
    int      restarting;   /* the radio starts anew: the idle screen says so */
    int      foreign;      /* the air unit heard is paired to another receiver: the idle screen says so */
} kg_goggles_link;

/* What the air unit said of itself; zeros and empty strings until it has */
typedef struct {
    int      version, kestrel;       /* its version message came; it runs fpvOS */
    int      stock[3], hardware, rf_hardware /* -1: not said */, project;
    uint32_t chip;
    uint32_t features;               /* kestrel-air's bits, radio::Ar8030Link::kAirFeat* */
    uint16_t camera;                 /* air::CamSetting */
    int      camera_listed;          /* its info listed them */
    const char *info;                /* "key=value" lines for AIR UNIT > INFO, "model" among them */
    const char *modes, *fov;         /* as its info lists them */
    int      settings;               /* its settings report came: what follows */
    int      width, height, fps, ev_x10, scene, saturation, sharpness, contrast, white_balance, rotated, focus, dnr;
    int      power_mw;               /* as it runs, stock's encoding (N+1: AUTO up to N) */
    float    power_dbm;              /* as it last said, 0: not known */
    int      low_power, camera_hot;
    int      temperature_c;          /* -100: not known */
    int      standby_known, standby;
    int      camera_lead;            /* it can hold its camera to a screen */
    int      takes_ar;               /* it polls the flight controller for AR when told to: sky command 0x47, 1 or 0 */
} kg_goggles_air;

/* The settings the program keeps, as they are in force */
typedef struct {
    int bandwidth_mhz, max_mcs, link_profile, refresh_sync, fcc_power;
    int power_mw;      /* TX Power as chosen, stock's encoding */
    int max_kbps, max_exposure_us, antiflicker_hz, strips, standby;
} kg_goggles_held;

/* The goggles themselves, every few seconds */
typedef struct {
    int     charge_pct, temperature_c;   /* -1; -100: not known */
    int64_t card_free;                   /* bytes, -1: no card */
} kg_goggles_self;

/* A picture's way to the screen, for HUD > Stats: ms */
typedef struct {
    uint64_t shown_us, capture_us;       /* CLOCK_MONOTONIC; the capture by the air unit's, 0: not known */
    float    air_ms, radio_ms, decode_ms, screen_ms;
    float    exposure_ms, readout_ms;    /* of the air unit's sensor, before the capture and within air_ms; 0: not said */
    int      radio_estimated;            /* radio_ms is not measured by one clock: a lower bound */
    int      keyframe, skipped;
} kg_goggles_shown;

typedef struct {
    int recording;           /* one runs */
    int source_screen;       /* its source: 1 the screen, 0 the stream as it comes */
    const char *failure;     /* why the last one ended or did not start, once; NULL: none */
} kg_goggles_recording;

/* What the program does by the library's settings and state */
typedef struct {
    int takes_keys;     /* the buttons are the library's: something is open. Else only Enter and Back are */
    int menu_open;
    int armed;          /* 1, 0; -1: the flight controller has not said */
    int hud_shown;
    int rec_source_screen, rec_on_arm, rec_indicator;
    int quiet_craft_battery, quiet_pairing, quiet_recording;   /* the program's own sounds the pilot turned off */
    kg_rect picture;    /* the whole live picture goes here, in the UI's pixels (the Stats page has a hole there); width 0: its usual place */
    int wants_still;    /* the gallery's live tile waits for kg_goggles_still() */
} kg_goggles_state;

typedef struct kg_goggles kg_goggles;

/* DISPLAY > Picture Size as kept, percent: the screen is opened before the UI is */
int kg_goggles_picture_size(const char *settings);

/* NULL, and why, when it cannot run (no assets) */
kg_goggles *kg_goggles_open(const kg_goggles_config *config, char *why, size_t why_size);
void kg_goggles_close(kg_goggles *g);

/* From any thread: a message of the flight controller's; a picture as it came (Annex B), for the camera IMU in it */
void kg_goggles_msp(kg_goggles *g, uint16_t function, const uint8_t *payload, size_t size);
void kg_goggles_picture(kg_goggles *g, const uint8_t *annexb, size_t size);

void kg_goggles_set_link(kg_goggles *g, const kg_goggles_link *link);
void kg_goggles_set_air(kg_goggles *g, const kg_goggles_air *air);
void kg_goggles_set_held(kg_goggles *g, const kg_goggles_held *held);
void kg_goggles_set_self(kg_goggles *g, const kg_goggles_self *self);
void kg_goggles_set_recording(kg_goggles *g, const kg_goggles_recording *recording);
void kg_goggles_shown_picture(kg_goggles *g, const kg_goggles_shown *shown);

/* The live picture as it is now, NV12 with one stride, at most 640x360: for the gallery's live tile (wants_still) */
void kg_goggles_still(kg_goggles *g, const uint8_t *nv12, int width, int height, int stride);

void kg_goggles_key(kg_goggles *g, int key, int repeat);
/* The screen is shared with another program's UI for a while (1): nothing open stays open and the HUD makes way; the flight
 * controller's OSD stays */
void kg_goggles_share(kg_goggles *g, int on);

/* One turn: draws what changed and gives it to present(). The microseconds until the next. Negative: it cannot go on. */
int kg_goggles_step(kg_goggles *g);
kg_goggles_state kg_goggles_get_state(const kg_goggles *g);

/* The version it was built as, "2026.12 (abc1234)" */
const char *kg_goggles_version(void);

#ifdef __cplusplus
}
#endif

#endif
