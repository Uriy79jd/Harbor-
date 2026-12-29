/* The encoder behind OpenHarmony's H.264 encoder. Its libavc_encoder.z.so has everything around it, but the part that turns pictures into H.264
 * is not in the public image: libavcenc_ohos.z.so, which it opens by name. Without it the system can record no video. This is that library, on
 * Cisco's OpenH264. The types are those of OpenHarmony's AvcEnc_Typedef.h. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "codec_api.h"
#define EXPORT extern "C" __attribute__((visibility("default")))

enum { MODE_CQP, MODE_CBR, MODE_VBR };
enum { YUV_420P };
enum { PROFILE_BASE };
enum { P_FRAME = 1, I_FRAME = 3, HEADER = 0 };           /* what the caller takes from encodedFrameType; any other is the header */
struct Init {
    uint32_t channel;
    void (*log)(uint32_t, int, uint8_t *, ...);
    uint32_t width, height, mode, rate, bits, qp, qpMax, qpMin, period, format;
    uint8_t range, primaries, transfer, matrix;
    uint32_t level, profile;
};
struct In {
    uint32_t format;
    uint64_t time;
    void *data[4];
    uint32_t width[4], height[4], stride[4], bits, idr;
};
struct Out {
    uint32_t type, last;
    void *to;
    uint32_t room, bytes;
    uint64_t time;
};
struct Encoder {
    ISVCEncoder *e;
    uint32_t width, height, rate, bits, mode;
    uint64_t n;
};

EXPORT uint32_t ReleaseEncoder(void *h) {
    Encoder *c = (Encoder *)h;
    if (!c) return 1;
    if (c->e) c->e->Uninitialize(), WelsDestroySVCEncoder(c->e);
    free(c);
    return 0;
}

EXPORT uint32_t InitEncoder(void **h, Init *i) {
    Encoder *c = (Encoder *)calloc(1, sizeof *c);
    if (!c) return 1;
    c->width = i->width, c->height = i->height, c->rate = i->rate ? i->rate : 30, c->bits = i->bits, c->mode = i->mode;
    if (WelsCreateSVCEncoder(&c->e) || !c->e) { free(c); return 1; }
    int quiet = WELS_LOG_ERROR;
    c->e->SetOption(ENCODER_OPTION_TRACE_LEVEL, &quiet);
    SEncParamExt p;
    c->e->GetDefaultParams(&p);
    p.iUsageType = CAMERA_VIDEO_REAL_TIME;
    p.iPicWidth = (int)i->width, p.iPicHeight = (int)i->height;
    p.fMaxFrameRate = (float)c->rate;
    p.iTargetBitrate = (int)i->bits;
    p.iMaxBitrate = i->mode == MODE_VBR ? (int)(i->bits + i->bits / 2) : UNSPECIFIED_BIT_RATE;
    p.iRCMode = i->mode == MODE_CQP ? RC_OFF_MODE : i->mode == MODE_VBR ? RC_QUALITY_MODE : RC_BITRATE_MODE;
    p.bEnableFrameSkip = false;                     /* every picture that comes in comes out */
    p.uiIntraPeriod = i->period > 100000 ? 0 : i->period;
    p.iMultipleThreadIdc = 1;
    p.eSpsPpsIdStrategy = CONSTANT_ID;
    p.iComplexityMode = MEDIUM_COMPLEXITY;
    p.iEntropyCodingModeFlag = i->profile != PROFILE_BASE;
    p.iSpatialLayerNum = 1, p.iTemporalLayerNum = 1;
    if (i->qpMax && i->qpMax <= 51 && i->qpMin < i->qpMax) p.iMaxQp = (int)i->qpMax, p.iMinQp = (int)i->qpMin;
    SSpatialLayerConfig *l = &p.sSpatialLayers[0];
    l->iVideoWidth = p.iPicWidth, l->iVideoHeight = p.iPicHeight, l->fFrameRate = p.fMaxFrameRate;
    l->iSpatialBitrate = p.iTargetBitrate, l->iMaxSpatialBitrate = p.iMaxBitrate;
    l->uiProfileIdc = i->profile == PROFILE_BASE ? PRO_BASELINE : PRO_MAIN;
    l->uiLevelIdc = LEVEL_UNKNOWN;                  /* the one that the size and the rate need */
    if (i->mode == MODE_CQP) l->iDLayerQp = (int)i->qp;
    l->sSliceArgument.uiSliceMode = SM_SINGLE_SLICE;
    l->bVideoSignalTypePresent = true, l->uiVideoFormat = 5, l->bFullRange = i->range;
    l->bColorDescriptionPresent = i->primaries && i->transfer && i->matrix;
    l->uiColorPrimaries = i->primaries, l->uiTransferCharacteristics = i->transfer, l->uiColorMatrix = i->matrix;
    if (c->e->InitializeExt(&p)) {
        if (i->log) i->log(i->channel, 3, (uint8_t *)"openh264 refuses %dx%d at %d, %d bits a second", (int)i->width, (int)i->height, (int)c->rate, (int)i->bits);
        ReleaseEncoder(c);
        return 1;
    }
    *h = c;
    return 0;
}

/* Without a picture it is asked for the header, or told that the end has come. */
EXPORT uint32_t EncodeProcess(void *h, In *in, Out *out) {
    Encoder *c = (Encoder *)h;
    if (!c || !out || !out->to) return 1;
    SFrameBSInfo f;
    memset(&f, 0, sizeof f);
    bool header = !in || !in->data[0];
    if (header) {
        if (c->e->EncodeParameterSets(&f)) return 1;
    } else {
        if (in->format != YUV_420P) return 1;
        if (in->bits && in->bits != c->bits && c->mode != MODE_CQP) {
            SBitrateInfo b = { SPATIAL_LAYER_ALL, (int)in->bits };
            if (!c->e->SetOption(ENCODER_OPTION_BITRATE, &b)) c->bits = in->bits;
        }
        if (in->idr) c->e->ForceIntraFrame(true);
        SSourcePicture s;
        memset(&s, 0, sizeof s);
        s.iColorFormat = videoFormatI420;
        s.iPicWidth = (int)c->width, s.iPicHeight = (int)c->height;
        for (int k = 0; k < 3; k++) s.pData[k] = (unsigned char *)in->data[k], s.iStride[k] = (int)in->stride[k];
        s.uiTimeStamp = (long long)(c->n++ * 1000 / c->rate);
        if (c->e->EncodeFrame(&s, &f)) return 1;
    }
    uint32_t n = 0;
    for (int k = 0; k < f.iLayerNum; k++) {
        const SLayerBSInfo &l = f.sLayerInfo[k];
        if (!header && l.uiLayerType == NON_VIDEO_CODING_LAYER) continue;       /* the header again; the caller has it and adds it where it wants it */
        uint32_t size = 0;
        for (int j = 0; j < l.iNalCount; j++) size += (uint32_t)l.pNalLengthInByte[j];
        if (size > out->room - n) return 1;
        memcpy((uint8_t *)out->to + n, l.pBsBuf, size), n += size;
    }
    out->bytes = n, out->last = 0, out->time = in ? in->time : 0;
    out->type = header ? HEADER : f.eFrameType == videoFrameTypeIDR || f.eFrameType == videoFrameTypeI ? I_FRAME : P_FRAME;
    return 0;
}
