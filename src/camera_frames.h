#pragma once

#define CHARTER_CAMERA_NAME L"Charter Streamer Camera"
#define CHARTER_CAMERA_CLSID L"{E63FE79F-F400-4120-B2D1-E282BB60418B}"
#define CHARTER_CAMERA_DLL L"CharterStreamerCamera.dll"
#define CHARTER_CAMERA_SETTINGS_KEY L"Software\\SuperNetwork\\CharterMediaPlayer"
#define CHARTER_CAMERA_CLASS_KEY L"Software\\Classes\\CLSID\\" CHARTER_CAMERA_CLSID
#define CHARTER_CAMERA_DEVICE_KEY L"Software\\Classes\\CLSID\\{860BB310-5D01-11D0-BD3B-00A0C911CE86}\\Instance\\" CHARTER_CAMERA_CLSID
#define CHARTER_CAMERA_MAPPING L"Local\\CharterStreamerCameraFrames-I420"
#define CAMERA_WIDTH 640
#define CAMERA_HEIGHT 360
#define CAMERA_PIXELS (CAMERA_WIDTH * CAMERA_HEIGHT)
#define CAMERA_FRAME_BYTES (CAMERA_PIXELS * 3 / 2)
#define CAMERA_FRAME_INTERVAL 333333LL

typedef struct CharterCameraFrames {
    volatile LONG sequence;
    volatile LONG active;
    volatile DWORD heartbeat;
    BYTE pixels[CAMERA_FRAME_BYTES];
} CharterCameraFrames;
