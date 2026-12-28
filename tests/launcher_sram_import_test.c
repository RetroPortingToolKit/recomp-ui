/* Native save import: size guard, status line, backup and atomic replace. */
#include "launcher_model.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <direct.h>
#define test_rmdir _rmdir
#else
#include <unistd.h>
#define test_rmdir rmdir
#endif

void launcher_binds_set_zapper(int mouse_enabled,int crosshair) {
    (void)mouse_enabled;(void)crosshair;
}

static void write_bytes(const char* path,size_t size,int value) {
    FILE* file=fopen(path,"wb");assert(file);
    for(size_t i=0;i<size;++i)assert(fputc(value,file)!=EOF);
    assert(fclose(file)==0);
}
static void check_bytes(const char* path,size_t size,int value) {
    FILE* file=fopen(path,"rb");assert(file);
    for(size_t i=0;i<size;++i)assert(fgetc(file)==value);
    assert(fgetc(file)==EOF);fclose(file);
}
/* A host that takes in and clears its save itself (GameInfo.native_save_host). */
static int host_takes=1,host_calls=0;static char host_source[1024];
static int host_import(void* ctx,const char* source,char* message,size_t size) {
    assert(ctx==&host_calls);++host_calls;snprintf(host_source,sizeof(host_source),"%s",source);
    if(!host_takes)snprintf(message,size,"Save import rejected: not of this game.");
    return !host_takes;
}
static int host_clear(void* ctx,char* message,size_t size) {
    (void)message;(void)size;assert(ctx==&host_calls);++host_calls;return !host_takes;
}
static int host_export(void* ctx,const char* destination,char* message,size_t size) {
    assert(ctx==&host_calls);++host_calls;snprintf(host_source,sizeof(host_source),"%s",destination);
    if(!host_takes)snprintf(message,size,"There is no save yet.");
    return !host_takes;
}
int main(int argc,char** argv) {
    assert(argc==2);char src[1024],dst[1024],bak[1040],shorter[1024],large[1024];
    snprintf(src,sizeof(src),"%s/source.sav",argv[1]);snprintf(dst,sizeof(dst),"%s/native.sav",argv[1]);
    snprintf(bak,sizeof(bak),"%s.bak",dst);snprintf(shorter,sizeof(shorter),"%s/truncated.sav",argv[1]);
    snprintf(large,sizeof(large),"%s/container.sav",argv[1]);
    write_bytes(src,131072,0x41);write_bytes(dst,131072,0x52);
    write_bytes(shorter,31,0x71);write_bytes(large,131073,0x81);
    LauncherModel* model=(LauncherModel*)calloc(1,sizeof(*model));assert(model);
    model->sram_path=dst;model->native_save_bytes=131072;
    launcher_model_import_sram(model,src);
    assert(strstr(model->sram_status,"Imported"));check_bytes(dst,131072,0x41);check_bytes(bak,131072,0x52);
    launcher_model_import_sram(model,shorter);
    assert(strstr(model->sram_status,"rejected"));check_bytes(dst,131072,0x41);check_bytes(bak,131072,0x52);
    launcher_model_import_sram(model,large);
    assert(strstr(model->sram_status,"rejected"));check_bytes(dst,131072,0x41);
    /* Selecting the current save leaves it and its backup untouched. */
    launcher_model_import_sram(model,dst);
    assert(strstr(model->sram_status,"already"));check_bytes(dst,131072,0x41);check_bytes(bak,131072,0x52);
    write_bytes(src,131072,0xaa);launcher_model_import_sram(model,src);
    assert(strstr(model->sram_status,"Imported"));check_bytes(dst,131072,0xaa);
    /* A missing nested target folder is created by the import itself. */
    char nested[1024],blocker[1024],blocked[1024],blocked_temp[1060];
    char nested_dir[1024],nested_parent[1024];
    snprintf(nested_parent,sizeof(nested_parent),"%s/new-profile",argv[1]);
    snprintf(nested_dir,sizeof(nested_dir),"%s/slot",nested_parent);
    snprintf(nested,sizeof(nested),"%s/native.sav",nested_dir);
    remove(nested);test_rmdir(nested_dir);test_rmdir(nested_parent);
    model->sram_path=nested;launcher_model_import_sram(model,src);
    assert(strstr(model->sram_status,"Imported"));check_bytes(nested,131072,0xaa);
    /* A regular file where a folder belongs fails cleanly: no staging file. */
    snprintf(blocker,sizeof(blocker),"%s/blocker",argv[1]);remove(blocker);write_bytes(blocker,1,0x01);
    snprintf(blocked,sizeof(blocked),"%s/sub/native.sav",blocker);
    snprintf(blocked_temp,sizeof(blocked_temp),"%s.import.tmp",blocked);
    model->sram_path=blocked;launcher_model_import_sram(model,src);
    assert(strstr(model->sram_status,"Could not import"));
    assert(!fopen(blocked_temp,"rb"));assert(!fopen(blocked,"rb"));check_bytes(blocker,1,0x01);
    assert(!remove(nested));assert(!test_rmdir(nested_dir));assert(!test_rmdir(nested_parent));assert(!remove(blocker));
    /* The launcher touches no file of such a save, and says what the host says. */
    const RecompLauncherCNativeSaveHost host={&host_calls,NULL,0,NULL,host_import,host_clear};
    model->sram_path=dst;model->native_save_host=&host;write_bytes(dst,131072,0x52);
    launcher_model_import_sram(model,shorter);
    assert(host_calls==1 && !strcmp(host_source,shorter) && !strcmp(model->sram_status,"Save imported."));
    host_takes=0;launcher_model_import_sram(model,src);
    assert(host_calls==2 && !strcmp(model->sram_status,"Save import rejected: not of this game."));
    launcher_model_clear_sram(model);assert(host_calls==3 && strstr(model->sram_status,"it was kept"));
    host_takes=1;launcher_model_clear_sram(model);assert(host_calls==4 && !model->sram_status[0]);
    check_bytes(dst,131072,0x52);
    /* A host without Export has none; one with it writes the file itself. */
    launcher_model_export_sram(model,src);assert(host_calls==4);
    RecompLauncherCNativeSaveHost exporter=host;exporter.export_file=host_export;model->native_save_host=&exporter;
    launcher_model_export_sram(model,"");assert(host_calls==4);
    launcher_model_export_sram(model,src);
    assert(host_calls==5 && !strcmp(host_source,src) && !strcmp(model->sram_status,"Save exported."));
    host_takes=0;launcher_model_export_sram(model,src);
    assert(host_calls==6 && !strcmp(model->sram_status,"There is no save yet."));check_bytes(src,131072,0xaa);
    model->sram_path=NULL;launcher_model_import_sram(model,src);launcher_model_clear_sram(model);assert(host_calls==6);
    free(model);return 0;
}
