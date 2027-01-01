#ifndef OP1_VIPER_SETTINGS_H
#define OP1_VIPER_SETTINGS_H

/* 07:03 and 07:83 exchange a big-endian unsigned 16-bit seconds field. */
#define SLEEP_MAX_SECONDS 65535
#define FPS_PRESET_COUNT 8

/* All functions return 1 on confirmed success, 0 on failure.
   A readable combination outside the preset list is reported as value -1.
   Stage table: profile, active stage, count, then five 7-byte stage records.
   Initialize desired from a fresh previous table; X/Y are big-endian. */
int readStages(unsigned char table[38]);
int factoryStageCpi(int index);
int writeStages(unsigned char previous[38], unsigned char desired[38]);
int readActiveStage(int *stage);
int writeActiveStage(int stage);
int readWirelessRateStored(int *rate);
int readCharging(int *charging);
int readReceiverConn(int *bitmap);
int readReceiverSlots(int *bitmap);
int readReceiverSlotVersions(unsigned char ver[8]);
int copyAssignment(int layer, int target, int source, const unsigned char *expected, const unsigned char *donor);
int readMapping(int layer, unsigned char ids[8], unsigned char records[8][7]);
#define CURVE_POINTS 250
#define CURVE_MAX_THRESHOLD 250
int readSetting(int key, int *value);
int writeSetting(int key, int value);
int lastPresetRollbackFailed(void);
void clearPresetRollbackFailed(void);
int lastLodRollbackFailed(void);
void clearLodRollbackFailed(void);
int readCurveThreshold(int mode, int *value);
int writeCurveThreshold(int mode, int value);
int readCustomCurve(float pts[CURVE_POINTS]);
int writeCustomCurve(const float pts[CURVE_POINTS]);
int lastCurveRestoreFailed(void);
void clearCurveRestoreFailed(void);


typedef struct {
    int verified;
    unsigned char protoVer;
    unsigned char modelId;
    char author[16];
} AuthFingerprintInfo;

int readAuthFingerprint(AuthFingerprintInfo *info);

#define WL_FLAG_ENABLE 0x01U
#define WL_FLAG_ARMED  0x02U
#define WL_FLAG_LOCKED 0x04U
#define WL_FLAG_MANUAL 0x08U

typedef struct {
    int supported;
    unsigned char flags;
    unsigned short delayUs;
    unsigned short lastLoadRelUs;
    unsigned short lastWaitUs;
    unsigned short minWaitUs;
    unsigned short maxWaitUs;
    unsigned short missCnt;
    unsigned int hitCnt;
    unsigned short onTimeStreak;
    unsigned short minDelayUs;
    unsigned short maxDelayUs;
} WiredLateReadInfo;

int readWiredLateRead(WiredLateReadInfo *info);
int writeWiredLateReadEnable(int enable, WiredLateReadInfo *after);
int resetWiredLateReadTelemetry(void);

#endif
