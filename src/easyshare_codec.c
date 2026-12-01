#include "easyshare_codec.h"
#include <bcrypt.h>
#include <compressapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static const char es_alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
static const char *const es_extensions[] = {"mp3","m4a","ogg","opus","flac","wav","aac",
    "mp4","m4v","mkv","webm","mov","avi","wma","aiff","aif","mid","midi","oga","3gp"};
static const char *const es_covers[] = {"","png","jpg","jpeg","webp"};
static const unsigned char es_magic[8] = {'C','E','S','H','A','R','E','1'};

static void es_error(wchar_t *out, size_t capacity, const wchar_t *message) {
    if (out && capacity) { wcsncpy(out, message, capacity - 1); out[capacity - 1] = 0; }
}
static uint32_t es_get32(const unsigned char *p) {
    return (uint32_t)p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24;
}
static void es_put32(unsigned char *p, uint32_t value) {
    for (int i = 0; i < 4; i++) p[i] = (unsigned char)(value >> (8*i));
}
static uint64_t es_get64(const unsigned char *p) {
    return es_get32(p) | (uint64_t)es_get32(p+4)<<32;
}
static void es_put64(unsigned char *p, uint64_t value) {
    es_put32(p, (uint32_t)value); es_put32(p+4, (uint32_t)(value>>32));
}
static uint32_t es_crc(const unsigned char *data, size_t length) {
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0; i < length; i++) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; bit++) crc = (crc>>1) ^ (0xEDB88320u & (0u-(crc&1)));
    }
    return ~crc;
}
static BOOL es_b64_encode(const unsigned char *data, size_t length, char *out, size_t capacity) {
    size_t needed = (length*8+5)/6;
    if (needed + 1 > capacity) return FALSE;
    uint32_t bits = 0; unsigned available = 0; size_t at = 0;
    for (size_t i = 0; i < length; i++) {
        bits = (bits<<8) | data[i]; available += 8;
        while (available >= 6) { available -= 6; out[at++] = es_alphabet[(bits>>available)&63]; }
    }
    if (available) out[at++] = es_alphabet[(bits<<(6-available))&63];
    out[at] = 0;
    return TRUE;
}
static BOOL es_b64_decode(const char *text, unsigned char *out, size_t capacity, size_t *length) {
    uint32_t bits = 0; unsigned available = 0; size_t at = 0, symbols = 0;
    for (; *text; text++) {
        const char *position = strchr(es_alphabet, *text);
        if (!position) return FALSE;
        bits = (bits<<6) | (unsigned)(position-es_alphabet); available += 6; symbols++;
        if (available >= 8) {
            available -= 8;
            if (at == capacity) return FALSE;
            out[at++] = (unsigned char)(bits>>available);
        }
    }
    if (symbols%4 == 1 || (available && (bits & ((1u<<available)-1)))) return FALSE;
    *length = at;
    return TRUE;
}
static int es_index(const char *value, const char *const *values, size_t count) {
    for (size_t i = 0; i < count; i++) if (!_stricmp(value, values[i])) return (int)i;
    return -1;
}
static BOOL es_utf8(const char *text, size_t capacity) {
    size_t length = strnlen(text, capacity);
    if (length == capacity) return FALSE;
    if (!length) return TRUE;
    for (size_t i = 0; i < length; i++) if ((unsigned char)text[i] < 32) return FALSE;
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, (int)length, NULL, 0) > 0;
}
static BOOL es_url(const char *url) {
    const char *host = !_strnicmp(url, "https://", 8) ? url+8 :
                       !_strnicmp(url, "http://", 7) ? url+7 : NULL;
    if (!host || !*host || *host == '/' || *host == '?' || *host == '#') return FALSE;
    size_t authority = strcspn(host, "/?#");
    if (!authority) return FALSE;
    for (size_t i = 0; i < authority; i++) if (host[i] == '@') return FALSE;
    for (const char *p = url; *p; p++) if ((unsigned char)*p <= 32 || *p == '\\' || *p == '"') return FALSE;
    return TRUE;
}
static BOOL es_youtube_id(const char *url, char id[12]) {
    const char *start = NULL;
    const char *prefixes[] = {"https://www.youtube.com/watch?v=","https://youtube.com/watch?v=",
        "https://music.youtube.com/watch?v=","https://youtu.be/"};
    for (unsigned i = 0; i < sizeof(prefixes)/sizeof(prefixes[0]); i++)
        if (!_strnicmp(url, prefixes[i], strlen(prefixes[i]))) start = url+strlen(prefixes[i]);
    if (!start || strlen(start) < 11 || (start[11] && start[11] != '&' && start[11] != '?' && start[11] != '#')) return FALSE;
    for (int i = 0; i < 11; i++) if (!strchr(es_alphabet, start[i])) return FALSE;
    memcpy(id, start, 11); id[11] = 0;
    return TRUE;
}
static BOOL es_field_write(unsigned char *data, size_t *used, const char *text) {
    size_t length = strlen(text);
    if (*used + length + 2 > ES_METADATA_CAP || length >= ES_METADATA_CAP) return FALSE;
    data[(*used)++] = (unsigned char)(length&127) | (length >= 128 ? 128 : 0);
    if (length >= 128) data[(*used)++] = (unsigned char)(length>>7);
    memcpy(data+*used, text, length); *used += length;
    return TRUE;
}
static BOOL es_field_read(const unsigned char **cursor, const unsigned char *end, char *out, size_t capacity) {
    if (*cursor == end) return FALSE;
    unsigned first = *(*cursor)++, length = first&127;
    if (first&128) {
        if (*cursor == end || **cursor >= 128) return FALSE;
        length |= (unsigned)*(*cursor)++<<7;
        if (length < 128) return FALSE;
    }
    if (length >= capacity || (size_t)(end-*cursor) < length || memchr(*cursor, 0, length)) return FALSE;
    memcpy(out, *cursor, length); out[length] = 0; *cursor += length;
    return es_utf8(out, capacity);
}
static BOOL es_manifest_write(const ESMedia *m, unsigned char data[ES_METADATA_CAP], size_t *length) {
    if (!es_utf8(m->url,sizeof(m->url)) || !es_utf8(m->title,sizeof(m->title)) ||
        !es_utf8(m->artist,sizeof(m->artist)) || !es_utf8(m->extension,sizeof(m->extension)) ||
        !es_utf8(m->cover_extension,sizeof(m->cover_extension))) return FALSE;
    int ext = es_index(m->extension,es_extensions,sizeof(es_extensions)/sizeof(es_extensions[0]));
    int cover = es_index(m->cover_extension,es_covers,sizeof(es_covers)/sizeof(es_covers[0]));
    if (ext < 0 || cover < 0 || (m->url[0] && !es_url(m->url))) return FALSE;
    char id[12]; BOOL youtube = es_youtube_id(m->url,id);
    size_t used = 3;
    data[0] = (unsigned char)ext; data[1] = (unsigned char)cover; data[2] = youtube ? 1 : 0;
    if (youtube) { memcpy(data+used,id,11); used += 11; }
    else if (!es_field_write(data,&used,m->url)) return FALSE;
    if (!es_field_write(data,&used,m->title) || !es_field_write(data,&used,m->artist)) return FALSE;
    *length = used;
    return TRUE;
}
static BOOL es_manifest_read(const unsigned char *data, size_t length, ESMedia *m) {
    memset(m,0,sizeof(*m));
    if (length < 3 || data[0] >= sizeof(es_extensions)/sizeof(es_extensions[0]) ||
        data[1] >= sizeof(es_covers)/sizeof(es_covers[0]) || data[2] > 1) return FALSE;
    strcpy(m->extension,es_extensions[data[0]]); strcpy(m->cover_extension,es_covers[data[1]]);
    const unsigned char *p = data+3, *end = data+length;
    if (data[2]) {
        if (end-p < 11) return FALSE;
        for (int i = 0; i < 11; i++) if (!p[i] || !strchr(es_alphabet,p[i])) return FALSE;
        snprintf(m->url,sizeof(m->url),"https://www.youtube.com/watch?v=%.11s",p); p += 11;
    } else if (!es_field_read(&p,end,m->url,sizeof(m->url))) return FALSE;
    return (!m->url[0] || es_url(m->url)) && es_field_read(&p,end,m->title,sizeof(m->title)) &&
        es_field_read(&p,end,m->artist,sizeof(m->artist)) && p == end;
}
static const char *es_token(const char *input) {
    if (!input || strnlen(input,ES_CODE_CAP+512) >= ES_CODE_CAP+512) return NULL;
    if (!strncmp(input,"ES1-",4) || !strncmp(input,"ESF1-",5)) return input;
    if (!_strnicmp(input,"https://",8) || !_strnicmp(input,"http://",7)) {
        const char *fragment = strstr(input,"#code=");
        if (fragment) return fragment+6;
    }
    return NULL;
}
BOOL es_code_encode(const ESMedia *media, char *code, size_t capacity) {
    unsigned char raw[ES_METADATA_CAP], payload[ES_METADATA_CAP+16], compressed[ES_METADATA_CAP];
    size_t length = 0, stored = 0; BOOL packed = FALSE;
    if (!code || capacity < 5 || !es_manifest_write(media,raw,&length) || !media->url[0]) return FALSE;
    if (length > 64) {
        COMPRESSOR_HANDLE compressor;
        if (CreateCompressor(COMPRESS_ALGORITHM_MSZIP,NULL,&compressor)) {
            SIZE_T size = 0;
            if (Compress(compressor,raw,length,compressed,sizeof(compressed),&size) && size < length) {
                stored = size; packed = TRUE;
            }
            CloseCompressor(compressor);
        }
    }
    if (!packed) stored = length;
    payload[0] = packed ? 1 : 0; payload[1] = (unsigned char)length; payload[2] = (unsigned char)(length>>8);
    memcpy(payload+3,packed ? compressed : raw,stored);
    es_put32(payload+3+stored,es_crc(payload,3+stored));
    memcpy(code,"ES1-",4);
    return es_b64_encode(payload,stored+7,code+4,capacity-4);
}
BOOL es_code_decode(const char *input, ESMedia *media) {
    const char *token = es_token(input);
    unsigned char payload[ES_METADATA_CAP+16], raw[ES_METADATA_CAP]; size_t size = 0;
    if (!token || strncmp(token,"ES1-",4) || !es_b64_decode(token+4,payload,sizeof(payload),&size) || size < 8) return FALSE;
    size_t length = payload[1] | (size_t)payload[2]<<8;
    if (!length || length > sizeof(raw) || payload[0] > 1 || es_crc(payload,size-4) != es_get32(payload+size-4)) return FALSE;
    if (payload[0]) {
        DECOMPRESSOR_HANDLE decompressor;
        if (!CreateDecompressor(COMPRESS_ALGORITHM_MSZIP,NULL,&decompressor)) return FALSE;
        SIZE_T actual = 0;
        BOOL ok = Decompress(decompressor,payload+3,size-7,raw,length,&actual);
        CloseDecompressor(decompressor);
        if (!ok || actual != length) return FALSE;
    } else {
        if (length != size-7) return FALSE;
        memcpy(raw,payload+3,length);
    }
    return es_manifest_read(raw,length,media) && media->url[0];
}
BOOL es_file_code(const char *input, char code[32]) {
    const char *token = es_token(input); unsigned char digest[12]; size_t length = 0;
    if (!token || strncmp(token,"ESF1-",5) || strlen(token) != 21 ||
        !es_b64_decode(token+5,digest,sizeof(digest),&length) || length != 12) return FALSE;
    strcpy(code,token); return TRUE;
}
static BOOL es_exact(HANDLE file, void *data, DWORD length, BOOL writing) {
    unsigned char *p = data;
    while (length) {
        DWORD done = 0;
        if (!(writing ? WriteFile(file,p,length,&done,NULL) : ReadFile(file,p,length,&done,NULL)) || !done) return FALSE;
        p += done; length -= done;
    }
    return TRUE;
}
static BOOL es_metadata_save(const wchar_t *media_path, const unsigned char *data, size_t length) {
    wchar_t path[4096];
    if (wcslen(media_path)+16 >= sizeof(path)/sizeof(path[0])) return FALSE;
    swprintf(path,sizeof(path)/sizeof(path[0]),L"%ls.charter-meta",media_path);
    HANDLE file = CreateFileW(path,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if (file == INVALID_HANDLE_VALUE) return FALSE;
    BOOL ok = es_exact(file,(void *)data,(DWORD)length,TRUE);
    CloseHandle(file);
    if (!ok) DeleteFileW(path);
    return ok;
}
BOOL es_metadata_load(const wchar_t *media_path, ESMedia *media) {
    wchar_t path[4096]; unsigned char data[ES_METADATA_CAP]; DWORD size = 0;
    if (wcslen(media_path)+16 >= sizeof(path)/sizeof(path[0])) return FALSE;
    swprintf(path,sizeof(path)/sizeof(path[0]),L"%ls.charter-meta",media_path);
    HANDLE file = CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    if (file == INVALID_HANDLE_VALUE) return FALSE;
    LARGE_INTEGER length; BOOL ok = GetFileSizeEx(file,&length) && length.QuadPart > 0 && length.QuadPart <= ES_METADATA_CAP;
    if (ok) ok = ReadFile(file,data,(DWORD)length.QuadPart,&size,NULL) && size == length.QuadPart &&
        es_manifest_read(data,size,media);
    CloseHandle(file); return ok;
}
BOOL es_metadata_store(const wchar_t *media_path, const ESMedia *media) {
    unsigned char data[ES_METADATA_CAP]; size_t length;
    return es_manifest_write(media,data,&length) && es_metadata_save(media_path,data,length);
}
static BOOL es_hash_start(BCRYPT_ALG_HANDLE *algorithm, BCRYPT_HASH_HANDLE *hash, const unsigned char header[56]) {
    return BCryptOpenAlgorithmProvider(algorithm,BCRYPT_SHA256_ALGORITHM,NULL,0) >= 0 &&
        BCryptCreateHash(*algorithm,hash,NULL,0,NULL,0,0) >= 0 && BCryptHashData(*hash,(PUCHAR)header,24,0) >= 0;
}
static void es_hash_close(BCRYPT_ALG_HANDLE algorithm, BCRYPT_HASH_HANDLE hash) {
    if (hash) BCryptDestroyHash(hash);
    if (algorithm) BCryptCloseAlgorithmProvider(algorithm,0);
}
static BOOL es_copy(HANDLE from, HANDLE to, uint64_t length, BCRYPT_HASH_HANDLE hash,
                    uint64_t *completed, uint64_t total, ESProgress progress, void *context) {
    unsigned char buffer[65536];
    while (length) {
        if (progress && !progress(*completed,total,context)) { SetLastError(ERROR_CANCELLED); return FALSE; }
        DWORD count = length > sizeof(buffer) ? sizeof(buffer) : (DWORD)length;
        if (!es_exact(from,buffer,count,FALSE) || (to != INVALID_HANDLE_VALUE && !es_exact(to,buffer,count,TRUE)) ||
            BCryptHashData(hash,buffer,count,0) < 0) return FALSE;
        length -= count; *completed += count;
        if (progress && !progress(*completed,total,context)) { SetLastError(ERROR_CANCELLED); return FALSE; }
    }
    return TRUE;
}
static BOOL es_temporary(const wchar_t *destination, wchar_t path[4096], HANDLE *file) {
    unsigned char random[8];
    if (wcslen(destination) > 4000 || BCryptGenRandom(NULL,random,sizeof(random),BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) return FALSE;
    swprintf(path,4096,L"%ls.%08lx%08lx.partial",destination,(unsigned long)es_get32(random),(unsigned long)es_get32(random+4));
    *file = CreateFileW(path,GENERIC_READ|GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    return *file != INVALID_HANDLE_VALUE;
}
static void es_digest_code(const unsigned char digest[32], char code[32]) {
    strcpy(code,"ESF1-"); es_b64_encode(digest,12,code+5,27);
}
BOOL es_package_write(const wchar_t *media_path, const wchar_t *cover_path,
    const ESMedia *media, const wchar_t *package_path, char code[32],
    ESProgress progress, void *context, wchar_t *error, size_t error_capacity) {
    HANDLE source = INVALID_HANDLE_VALUE, cover = INVALID_HANDLE_VALUE, target = INVALID_HANDLE_VALUE;
    BCRYPT_ALG_HANDLE algorithm = NULL; BCRYPT_HASH_HANDLE hash = NULL;
    unsigned char manifest[ES_METADATA_CAP], header[56] = {0}, digest[32]; size_t manifest_size;
    wchar_t temporary[4096] = L""; LARGE_INTEGER size, cover_size = {0}; BOOL ok = FALSE;
    es_error(error,error_capacity,L"Could not create the share file. Check the location and free space.");
    if (!es_manifest_write(media,manifest,&manifest_size)) goto done;
    source = CreateFileW(media_path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_FLAG_SEQUENTIAL_SCAN,NULL);
    if (source == INVALID_HANDLE_VALUE || !GetFileSizeEx(source,&size) || size.QuadPart <= 0) goto done;
    if (cover_path && *cover_path) {
        cover = CreateFileW(cover_path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_FLAG_SEQUENTIAL_SCAN,NULL);
        if (cover == INVALID_HANDLE_VALUE || !GetFileSizeEx(cover,&cover_size) || cover_size.QuadPart <= 0 || cover_size.QuadPart > 8*1024*1024) goto done;
    }
    if ((cover_size.QuadPart > 0) != (media->cover_extension[0] != 0)) goto done;
    memcpy(header,es_magic,8); es_put32(header+8,(uint32_t)manifest_size);
    es_put32(header+12,(uint32_t)cover_size.QuadPart); es_put64(header+16,(uint64_t)size.QuadPart);
    if (!es_temporary(package_path,temporary,&target) || !es_hash_start(&algorithm,&hash,header) ||
        !es_exact(target,header,sizeof(header),TRUE) || !es_exact(target,manifest,(DWORD)manifest_size,TRUE) ||
        BCryptHashData(hash,manifest,(ULONG)manifest_size,0) < 0) goto done;
    uint64_t completed = 0, total = (uint64_t)size.QuadPart+(uint64_t)cover_size.QuadPart;
    if (cover != INVALID_HANDLE_VALUE && !es_copy(cover,target,(uint64_t)cover_size.QuadPart,hash,&completed,total,progress,context)) goto done;
    if (!es_copy(source,target,(uint64_t)size.QuadPart,hash,&completed,total,progress,context) ||
        BCryptFinishHash(hash,digest,sizeof(digest),0) < 0) goto done;
    LARGE_INTEGER offset; offset.QuadPart = 24;
    if (!SetFilePointerEx(target,offset,NULL,FILE_BEGIN) || !es_exact(target,digest,sizeof(digest),TRUE) || !FlushFileBuffers(target)) goto done;
    CloseHandle(target); target = INVALID_HANDLE_VALUE;
    if (!MoveFileExW(temporary,package_path,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) goto done;
    temporary[0] = 0; es_digest_code(digest,code); ok = TRUE;
done:
    if (source != INVALID_HANDLE_VALUE) CloseHandle(source);
    if (cover != INVALID_HANDLE_VALUE) CloseHandle(cover);
    if (target != INVALID_HANDLE_VALUE) CloseHandle(target);
    if (*temporary) DeleteFileW(temporary);
    es_hash_close(algorithm,hash);
    return ok;
}
static void es_output_name(const ESMedia *media, const char *code, wchar_t name[256]) {
    wchar_t title[513];
    if (!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,media->title,-1,title,513) || !*title) wcscpy(title,L"Shared media");
    size_t length = wcslen(title); if (length > 120) length = 120;
    for (size_t i = 0; i < length; i++) if (title[i] < 32 || wcschr(L"<>:\"/\\|?*",title[i])) title[i] = L'_';
    while (length && (title[length-1] == L' ' || title[length-1] == L'.')) length--;
    title[length] = 0;
    swprintf(name,256,L"%ls [EasyShare %.8hs].%hs",*title ? title : L"Shared media",code+5,media->extension);
}
BOOL es_package_import(const wchar_t *package_path, const wchar_t *directory,
    const char *expected_code, ESMedia *media, wchar_t *output, size_t output_capacity,
    ESProgress progress, void *context, wchar_t *error, size_t error_capacity) {
    HANDLE source = INVALID_HANDLE_VALUE, target = INVALID_HANDLE_VALUE;
    BCRYPT_ALG_HANDLE algorithm = NULL; BCRYPT_HASH_HANDLE hash = NULL;
    unsigned char header[56], manifest[ES_METADATA_CAP], digest[32], *cover = NULL;
    wchar_t temporary[4096] = L"", destination[4096] = L"", cover_destination[4096] = L"";
    BOOL committed = FALSE, cover_committed = FALSE, ok = FALSE; LARGE_INTEGER size;
    es_error(error,error_capacity,L"This share file is incomplete or damaged, or there is not enough free space.");
    if (output && output_capacity) output[0] = 0;
    source = CreateFileW(package_path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_FLAG_SEQUENTIAL_SCAN,NULL);
    if (source == INVALID_HANDLE_VALUE || !GetFileSizeEx(source,&size) || size.QuadPart < 56 ||
        !es_exact(source,header,sizeof(header),FALSE) || memcmp(header,es_magic,8)) goto done;
    uint32_t manifest_size = es_get32(header+8), cover_size = es_get32(header+12);
    uint64_t media_size = es_get64(header+16), completed = 0;
    if (!manifest_size || manifest_size > sizeof(manifest) || cover_size > 8*1024*1024 || !media_size ||
        media_size > (uint64_t)size.QuadPart || (uint64_t)manifest_size+cover_size+media_size+56 != (uint64_t)size.QuadPart ||
        !es_exact(source,manifest,manifest_size,FALSE) || !es_manifest_read(manifest,manifest_size,media) ||
        ((cover_size > 0) != (media->cover_extension[0] != 0))) goto done;
    char code[32]; es_digest_code(header+24,code);
    if (expected_code && *expected_code && strcmp(expected_code,code)) {
        es_error(error,error_capacity,L"This is not the share file for that EasyShare code."); goto done;
    }
    if (wcslen(directory) > 3400 || !output || output_capacity < 4096) goto done;
    if (!CreateDirectoryW(directory,NULL) && GetLastError() != ERROR_ALREADY_EXISTS) goto done;
    wchar_t name[256]; es_output_name(media,code,name);
    swprintf(destination,4096,L"%ls\\%ls",directory,name);
    if (!es_temporary(destination,temporary,&target) || !es_hash_start(&algorithm,&hash,header) ||
        BCryptHashData(hash,manifest,manifest_size,0) < 0) goto done;
    if (cover_size) {
        cover = malloc(cover_size);
        if (!cover || !es_exact(source,cover,cover_size,FALSE) || BCryptHashData(hash,cover,cover_size,0) < 0) goto done;
    }
    if (!es_copy(source,target,media_size,hash,&completed,media_size,progress,context) ||
        BCryptFinishHash(hash,digest,sizeof(digest),0) < 0 || memcmp(digest,header+24,sizeof(digest)) ||
        !FlushFileBuffers(target)) goto done;
    CloseHandle(target); target = INVALID_HANDLE_VALUE;
    /* No existing library file is ever replaced by an incoming package. */
    for (unsigned attempt = 0; attempt < 1000; attempt++) {
        if (attempt) swprintf(destination,4096,L"%ls\\EasyShare %.16hs (%u).%hs",directory,code+5,attempt,media->extension);
        if (MoveFileExW(temporary,destination,MOVEFILE_WRITE_THROUGH)) { committed = TRUE; break; }
        if (GetLastError() != ERROR_ALREADY_EXISTS && GetLastError() != ERROR_FILE_EXISTS) goto done;
    }
    if (!committed) goto done;
    temporary[0] = 0;
    if (cover_size) {
        swprintf(cover_destination,4096,L"%ls.easyshare-cover.%hs",destination,media->cover_extension);
        HANDLE image = CreateFileW(cover_destination,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
        if (image == INVALID_HANDLE_VALUE) goto done;
        cover_committed = TRUE;
        BOOL saved = es_exact(image,cover,cover_size,TRUE); CloseHandle(image);
        if (!saved) goto done;
    }
    if (!es_metadata_save(destination,manifest,manifest_size)) goto done;
    wcscpy(output,destination); ok = TRUE;
done:
    if (source != INVALID_HANDLE_VALUE) CloseHandle(source);
    if (target != INVALID_HANDLE_VALUE) CloseHandle(target);
    if (*temporary) DeleteFileW(temporary);
    if (!ok && committed) DeleteFileW(destination);
    if (!ok && cover_committed) DeleteFileW(cover_destination);
    free(cover); es_hash_close(algorithm,hash);
    return ok;
}
