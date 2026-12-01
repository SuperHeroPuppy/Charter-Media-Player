#ifndef CHARTER_EASYSHARE_CODEC_H
#define CHARTER_EASYSHARE_CODEC_H
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <windows.h>
#include <stddef.h>
#include <stdint.h>

#define ES_CODE_CAP 16384
#define ES_METADATA_CAP 8192
typedef struct ESMedia {
    char url[2049];
    char title[3073];
    char artist[2049];
    char extension[16];
    char cover_extension[8];
} ESMedia;
typedef BOOL (*ESProgress)(uint64_t completed, uint64_t total, void *context);

BOOL es_code_encode(const ESMedia *media, char *code, size_t capacity);
BOOL es_code_decode(const char *input, ESMedia *media);
BOOL es_file_code(const char *input, char code[32]);
BOOL es_metadata_load(const wchar_t *media_path, ESMedia *media);
BOOL es_metadata_store(const wchar_t *media_path, const ESMedia *media);
BOOL es_package_write(const wchar_t *media_path, const wchar_t *cover_path,
    const ESMedia *media, const wchar_t *package_path, char code[32],
    ESProgress progress, void *context, wchar_t *error, size_t error_capacity);
BOOL es_package_import(const wchar_t *package_path, const wchar_t *directory,
    const char *expected_code, ESMedia *media, wchar_t *output, size_t output_capacity,
    ESProgress progress, void *context, wchar_t *error, size_t error_capacity);
#endif
