#include "include.h"
#include "hid_usage.h"
#include "ble_hid_service.h"


#define TRACE_EN                1

#if TRACE_EN
#define TRACE(...)              my_printf(__VA_ARGS__)
#define TRACE_R(...)            my_print_r(__VA_ARGS__)
#else // !TRACE_EN
#define TRACE(...)
#define TRACE_R(...)
#endif // TRACE_EN

////IOS
//#define IOS_OPEN_OR_SWITCH_CAMERA_X_VALUE      -100  //VALUE: -2047 ~ 2047
//#define IOS_OPEN_OR_SWITCH_CAMERA_Y_VALUE      -370
//
//#define IOS_ZOOM_PREPARE_X_VALUE               -680
//#define IOS_ZOOM_PREPARE_Y_VALUE               -880
//#define IOS_ZOOM_LIMIT_CNT_VALUE               50
//#define IOS_ZOOM_STEP_VALUE                    8
//
//#define IOS_FOCUS_PLATE_X_VALUE                -750
//#define IOS_FOCUS_PLATE_Y_VALUE                -1800
//
//static uint8_t ios_zoom_cnt = 0;
//
////ANDROID
//#define ANDROID_OPEN_OR_SWITCH_CAMERA_X_VALUE  3300   //VALUE: 0 ~ 4096
//#define ANDROID_OPEN_OR_SWITCH_CAMERA_Y_VALUE  3500
//
//#define ANDROID_ZOOM_ID0_PREPARE_X_VALUE       2050
//#define ANDROID_ZOOM_ID0_PREPARE_Y_VALUE       1000
//
//#define ANDROID_ZOOM_IN_ID1_START_X_VALUE      2050
//#define ANDROID_ZOOM_IN_ID1_START_Y_VALUE      1500
//#define ANDROID_ZOOM_IN_ID1_LIMIT_Y_VALUE      2500
//
//#define ANDROID_ZOOM_OUT_ID1_START_X_VALUE     2050
//#define ANDROID_ZOOM_OUT_ID1_START_Y_VALUE     2500
//#define ANDROID_ZOOM_OUT_ID1_LIMIT_Y_VALUE     1500
//
//#define ANDROID_FOCUS_PLATE_X_VALUE            2048
//#define ANDROID_FOCUS_PLATE_Y_VALUE            2048
//
//static uint16_t android_zoom_y_val = 0;


bool ble_hid_event_selfie(u16 msg)
{
    //uint8_t is_android = (PEER_DEVICE_TYPE_ANDROID == ble_hid_peer_device_type_get());

    switch (msg & BLE_HID_MSG_MASK) {
        case BLE_HID_MSG_PHOTOGRAPH:
            TRACE("BLE_HID_MSG_PHOTOGRAPH\n");
            ble_hid_send_consumer_cmd(HID_CCC_VOLUME_INCREMENT);
            ble_hid_send_consumer_cmd(HID_CCC_RELEASE);
            break;

//        case BLE_HID_MSG_VCR_START:
//            TRACE("BLE_HID_MSG_VCR_START\n");
//                // ble_hid_send_consumer_cmd(HID_CCC_VCR_PLUS);
//                // ble_hid_send_consumer_cmd(HID_CCC_RELEASE);
//                ble_hid_send_consumer_cmd(HID_CCC_VOLUME_INCREMENT);
//            break;
//
//        case BLE_HID_MSG_VCR_STOP:
//            TRACE("BLE_HID_MSG_VCR_STOP\n");
//                ble_hid_send_consumer_cmd(HID_CCC_RELEASE);
//            break;
//
//        case BLE_HID_MSG_OPEN_OR_SWITCH_CAMERA:
//            TRACE("BLE_HID_MSG_OPEN_OR_SWITCH_CAMERA\n");
//            if (is_android) {
//                ble_hid_send_touch_cmd(1, 0, ANDROID_OPEN_OR_SWITCH_CAMERA_X_VALUE, ANDROID_OPEN_OR_SWITCH_CAMERA_Y_VALUE);
//                ble_hid_send_touch_cmd(0, 0, ANDROID_OPEN_OR_SWITCH_CAMERA_X_VALUE, ANDROID_OPEN_OR_SWITCH_CAMERA_Y_VALUE);
//            } else {
//                ble_hid_send_mouse_control(0);
//                ble_hid_send_mouse_location(HID_MOUSE_X_MAX, HID_MOUSE_Y_MAX);
//                ble_hid_send_mouse_location(HID_MOUSE_X_MAX, HID_MOUSE_Y_MAX);
//                ble_hid_send_mouse_location(HID_MOUSE_X_MAX, HID_MOUSE_Y_MAX);
//                ble_hid_send_mouse_control(0);
//                ble_hid_send_mouse_location(IOS_OPEN_OR_SWITCH_CAMERA_X_VALUE, IOS_OPEN_OR_SWITCH_CAMERA_Y_VALUE);
//                ble_hid_send_mouse_control(1);
//                ble_hid_send_mouse_control(0);
//            }
//            break;
//
//        case BLE_HID_MSG_ZOOM_IN_PREPARE:
//            TRACE("BLE_HID_MSG_ZOOM_IN_PREPARE\n");
//            if (is_android) {
//                ble_hid_send_touch_cmd(1, 0, ANDROID_ZOOM_ID0_PREPARE_X_VALUE, ANDROID_ZOOM_ID0_PREPARE_Y_VALUE);
//                ble_hid_send_touch_cmd(1, 1, ANDROID_ZOOM_IN_ID1_START_X_VALUE, ANDROID_ZOOM_IN_ID1_START_Y_VALUE);
//                android_zoom_y_val = ANDROID_ZOOM_IN_ID1_START_Y_VALUE;
//            } else {
//                ble_hid_send_mouse_control(0);
//                ble_hid_send_mouse_location(HID_MOUSE_X_MAX, HID_MOUSE_Y_MAX);
//                ble_hid_send_mouse_location(HID_MOUSE_X_MAX, HID_MOUSE_Y_MAX);
//                ble_hid_send_mouse_location(HID_MOUSE_X_MAX, HID_MOUSE_Y_MAX);
//                ble_hid_send_mouse_control(0);
//                ble_hid_send_mouse_location(IOS_ZOOM_PREPARE_X_VALUE, IOS_ZOOM_PREPARE_Y_VALUE);
//                ble_hid_send_mouse_control(1);
//            }
//            break;
//
//        /* The adjustment speed is determined by the following step values and the key frequency, see bsp_key.h */
//        case BLE_HID_MSG_ZOOM_IN:
//            TRACE("BLE_HID_MSG_ZOOM_IN\n");
//            if (is_android) {
//                android_zoom_y_val += 50;
//                if (android_zoom_y_val >= ANDROID_ZOOM_IN_ID1_LIMIT_Y_VALUE) {
//                    ble_hid_send_touch_cmd(0, 1, ANDROID_ZOOM_IN_ID1_START_X_VALUE, android_zoom_y_val);
//                    android_zoom_y_val = ANDROID_ZOOM_IN_ID1_START_Y_VALUE;
//                }
//                ble_hid_send_touch_cmd(1, 1, ANDROID_ZOOM_IN_ID1_START_X_VALUE, android_zoom_y_val);
//            } else {
//                if (ios_zoom_cnt >= IOS_ZOOM_LIMIT_CNT_VALUE) {
//                    ble_hid_send_mouse_control(0);
//                    ble_hid_send_mouse_location(-(ios_zoom_cnt*IOS_ZOOM_STEP_VALUE), 0);
//                    ble_hid_send_mouse_control(1);
//                    ios_zoom_cnt = 0;
//                } else {
//                    ios_zoom_cnt++;
//                    ble_hid_send_mouse_location(IOS_ZOOM_STEP_VALUE, 0);
//                }
//            }
//            break;
//
//        case BLE_HID_MSG_ZOOM_IN_STOP:
//            TRACE("BLE_HID_MSG_ZOOM_IN_STOP\n");
//            if (is_android) {
//                ble_hid_send_touch_cmd(0, 0, ANDROID_ZOOM_ID0_PREPARE_X_VALUE, ANDROID_ZOOM_ID0_PREPARE_Y_VALUE);
//                ble_hid_send_touch_cmd(0, 1, ANDROID_ZOOM_IN_ID1_START_X_VALUE, ANDROID_ZOOM_IN_ID1_START_Y_VALUE);
//            } else {
//                ble_hid_send_mouse_control(0);
//                ble_hid_send_mouse_location(-(ios_zoom_cnt*IOS_ZOOM_STEP_VALUE), 0);
//                ble_hid_send_mouse_control(0);
//                ios_zoom_cnt = 0;
//            }
//            break;
//
//        case BLE_HID_MSG_ZOOM_OUT_PREPARE:
//            TRACE("BLE_HID_MSG_ZOOM_OUT_PREPARE\n");
//            if (is_android) {
//                ble_hid_send_touch_cmd(1, 0, ANDROID_ZOOM_ID0_PREPARE_X_VALUE, ANDROID_ZOOM_ID0_PREPARE_Y_VALUE);
//                ble_hid_send_touch_cmd(1, 1, ANDROID_ZOOM_OUT_ID1_START_X_VALUE, ANDROID_ZOOM_OUT_ID1_START_Y_VALUE);
//                android_zoom_y_val = ANDROID_ZOOM_OUT_ID1_START_Y_VALUE;
//            } else {
//                ble_hid_send_mouse_control(0);
//                ble_hid_send_mouse_location(HID_MOUSE_X_MAX, HID_MOUSE_Y_MAX);
//                ble_hid_send_mouse_location(HID_MOUSE_X_MAX, HID_MOUSE_Y_MAX);
//                ble_hid_send_mouse_location(HID_MOUSE_X_MAX, HID_MOUSE_Y_MAX);
//                ble_hid_send_mouse_control(0);
//                ble_hid_send_mouse_location(IOS_ZOOM_PREPARE_X_VALUE, IOS_ZOOM_PREPARE_Y_VALUE);
//                ble_hid_send_mouse_control(1);
//            }
//            break;
//
//        /* The adjustment speed is determined by the following step values and the key frequency, see bsp_key.h */
//        case BLE_HID_MSG_ZOOM_OUT:
//            TRACE("BLE_HID_MSG_ZOOM_OUT\n");
//            if (is_android) {
//                    android_zoom_y_val -= 50;
//                    if (android_zoom_y_val <= ANDROID_ZOOM_OUT_ID1_LIMIT_Y_VALUE) {
//                        ble_hid_send_touch_cmd(0, 1, ANDROID_ZOOM_OUT_ID1_START_X_VALUE, android_zoom_y_val);
//                        android_zoom_y_val = ANDROID_ZOOM_OUT_ID1_START_Y_VALUE;
//                    }
//                    ble_hid_send_touch_cmd(1, 1, ANDROID_ZOOM_OUT_ID1_START_X_VALUE, android_zoom_y_val);
//            } else {
//                if (ios_zoom_cnt >= IOS_ZOOM_LIMIT_CNT_VALUE) {
//                    ble_hid_send_mouse_control(0);
//                    ble_hid_send_mouse_location(ios_zoom_cnt*IOS_ZOOM_STEP_VALUE, 0);
//                    ble_hid_send_mouse_control(1);
//                    ios_zoom_cnt = 0;
//                } else {
//                    ios_zoom_cnt++;
//                    ble_hid_send_mouse_location(-IOS_ZOOM_STEP_VALUE, 0);
//                }
//            }
//            break;
//
//        case BLE_HID_MSG_ZOOM_OUT_STOP:
//            TRACE("BLE_HID_MSG_ZOOM_OUT_STOP\n");
//            if (is_android) {
//                ble_hid_send_touch_cmd(0, 0, ANDROID_ZOOM_ID0_PREPARE_X_VALUE, ANDROID_ZOOM_ID0_PREPARE_Y_VALUE);
//                ble_hid_send_touch_cmd(0, 1, ANDROID_ZOOM_OUT_ID1_START_X_VALUE, ANDROID_ZOOM_OUT_ID1_START_Y_VALUE);
//            } else {
//                ble_hid_send_mouse_control(0);
//                ble_hid_send_mouse_location(ios_zoom_cnt*IOS_ZOOM_STEP_VALUE, 0);
//                ble_hid_send_mouse_control(0);
//                ios_zoom_cnt = 0;
//            }
//            break;
//
//        case BLE_HID_MSG_FOCUS_PLATE:
//            TRACE("BLE_HID_MSG_FOCUS_PLATE\n");
//            if (is_android) {
//                 ble_hid_send_touch_cmd(1, 0, ANDROID_FOCUS_PLATE_X_VALUE, ANDROID_FOCUS_PLATE_Y_VALUE);
//                 ble_hid_send_touch_cmd(0, 0, ANDROID_FOCUS_PLATE_X_VALUE, ANDROID_FOCUS_PLATE_Y_VALUE);
//            } else {
//                ble_hid_send_mouse_control(0);
//                ble_hid_send_mouse_location(HID_MOUSE_X_MAX, HID_MOUSE_Y_MAX);
//                ble_hid_send_mouse_location(HID_MOUSE_X_MAX, HID_MOUSE_Y_MAX);
//                ble_hid_send_mouse_location(HID_MOUSE_X_MAX, HID_MOUSE_Y_MAX);
//                ble_hid_send_mouse_control(0);
//                ble_hid_send_mouse_location(IOS_FOCUS_PLATE_X_VALUE, IOS_FOCUS_PLATE_Y_VALUE);
//                ble_hid_send_mouse_control(1);
//                ble_hid_send_mouse_control(0);
//            }
//            break;

        default:
            /* event invalid */
            return false;
    }

    return true;
}

