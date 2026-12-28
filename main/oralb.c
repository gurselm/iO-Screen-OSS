#include "oralb.h"

#include <string.h>

bool oralb_parse(const uint8_t *mfg, size_t len, oralb_adv_t *out)
{
    if (!mfg || len < 2 || (mfg[0] | (mfg[1] << 8)) != ORALB_COMPANY_ID) {
        return false;
    }
    const uint8_t *d = mfg + 2;
    size_t n = len - 2;
    if (n != 9 && n != 11) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    out->protocol = d[0];
    out->model_id = d[1];
    out->state = d[3];
    out->pressure_raw = d[4];
    out->brush_time_s = (uint16_t)(d[5] * 60 + d[6]);
    out->mode = d[7];
    out->sector_raw = d[8];
    if (n == 11) {
        out->has_sector_info = true;
        out->sector_timer = d[9];
        out->num_sectors = d[10];
    }
    out->is_io = out->model_id >= 48 && out->model_id <= 54;
    return true;
}

oralb_pressure_t oralb_pressure(uint8_t raw)
{
    if (raw & 0x08) {
        return ORALB_PRESSURE_POWER_BUTTON;
    }
    if (raw & 0x04) {
        return ORALB_PRESSURE_BUTTON;
    }
    if (raw & 0x80) {
        return ORALB_PRESSURE_HIGH;
    }
    return ORALB_PRESSURE_NORMAL;
}

int oralb_sector_count(const oralb_adv_t *a)
{
    int c = a->has_sector_info ? (a->num_sectors & 0x07) : 0;
    return c ? c : 4;
}

int oralb_sector(const oralb_adv_t *a)
{
    int q = a->sector_raw & 0x07;
    if (q == 0) {
        return 0;
    }
    if (q == 7) {
        /* 7 = the last sector of the program. */
        return oralb_sector_count(a);
    }
    return q;
}

const char *oralb_state_str(uint8_t s)
{
    switch (s) {
    case ORALB_STATE_INIT: return "Starting";
    case ORALB_STATE_IDLE: return "Idle";
    case ORALB_STATE_RUNNING: return "Brushing";
    case ORALB_STATE_CHARGING: return "Charging";
    case ORALB_STATE_SETUP: return "Setup";
    case ORALB_STATE_FLIGHT_MENU: return "Travel menu";
    case ORALB_STATE_SELECTION_MENU: return "Menu";
    case ORALB_STATE_OFF: return "Off";
    case ORALB_STATE_POST_BRUSH: return "Done";
    case ORALB_STATE_SLEEPING: return "Sleeping";
    case ORALB_STATE_TRANSPORT: return "Transport";
    default: return "Unknown";
    }
}

const char *oralb_mode_str(bool is_io, uint8_t m)
{
    if (is_io) {
        switch (m) {
        case 0: return "Daily Clean";
        case 1: return "Sensitive";
        case 2: return "Gum Care";
        case 3: return "Whiten";
        case 4: return "Intense";
        case 5: return "Super Sensitive";
        case 6: return "Tongue Clean";
        case 8: return "Settings";
        case 9: return "Off";
        case 11: return "Smart Adapt";
        default: return "";
        }
    }
    switch (m) {
    case 0: return "Off";
    case 1: return "Daily Clean";
    case 2: return "Sensitive";
    case 3: return "Massage";
    case 4: return "Whitening";
    case 5: return "Deep Clean";
    case 6: return "Tongue Clean";
    case 7: return "Turbo";
    default: return "";
    }
}

const char *oralb_model_str(uint8_t id)
{
    switch (id) {
    case 52: return "iO 4";
    case 53: return "iO 5";
    case 48: case 49: case 50: case 54: return "iO";
    default: break;
    }
    if (id <= 2) return "Triumph";
    if (id >= 32 && id <= 41) return "Genius";
    if (id >= 64 && id <= 70) return "Smart";
    if (id >= 80 && id <= 87) return "Pro";
    if (id >= 112 && id <= 119) return "Genius X";
    return "Oral-B";
}
