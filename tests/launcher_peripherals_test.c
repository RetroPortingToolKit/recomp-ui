/* Host-backed selection failures must preserve the active device and boot. */
#include "launcher_model.c"
#include <assert.h>
#include <time.h>
void launcher_binds_set_zapper(int a,int b) {(void)a;(void)b;}
static int calls,apply_accepted;
static int import_ok,import_notified;
#ifdef _WIN32
static DWORD ui_thread;
static void mark_ui(void) {ui_thread=GetCurrentThreadId();}
static int on_ui(void) {return ui_thread==GetCurrentThreadId();}
static void pause_test(void) {Sleep(1);}
#else
static pthread_t ui_thread;
static void mark_ui(void) {ui_thread=pthread_self();}
static int on_ui(void) {return pthread_equal(ui_thread,pthread_self());}
static void pause_test(void) {struct timespec t={0,1000000};nanosleep(&t,NULL);}
#endif
static int import_system(const char* source,char* out,size_t out_cap,char* error,size_t cap) {
    assert(!strcmp(source,"owned-system-source"));
    if(!import_ok) {snprintf(error,cap,"Missing required system content.");return 0;}
    FILE* f=fopen("peripheral-import-boot.app","wb");assert(f);
    assert(fwrite("verified fixture",1,16,f)==16);assert(!fclose(f));
    snprintf(out,out_cap,"peripheral-import-boot.app");return 1;
}
static void imported(const char* path) {
    assert(on_ui());
    assert(!strcmp(path,"peripheral-import-boot.app"));++import_notified;
}
static void wait_import(LauncherModel* m) {
    while(m->setup_preparing) {
        pause_test();launcher_model_poll_prepare_disc(m);
    }
}
static int apply(void* ctx,int slot,const RecompLauncherCPeripheralConfig* c,char* error,size_t cap) {
    assert(ctx==&calls && slot==0);++calls;
    if(!apply_accepted)snprintf(error,cap,"Image is in use.");
    return apply_accepted;
}
int main(void) {
    LauncherModel* m=calloc(1,sizeof *m);assert(m);
    m->rom_present=true;strcpy(m->rom_size,"256 bytes");
    assert(launcher_model_can_launch(m)); /* old hosts keep their behavior */
    const RecompLauncherCPeripheralKind kinds[]={{"None",0},{"Keyboard",0},{"Image",1}};
    RecompLauncherCPeripheral p={0};p.kinds=kinds;p.num_kinds=3;p.config.kind=1;p.ready=1;
    m->peripherals=&p;m->num_peripherals=1;m->peripheral_apply_cb=apply;m->peripheral_ctx=&calls;
    RecompLauncherCPeripheralConfig next={0};next.kind=2;next.read_only=1;
    assert(!launcher_model_set_peripheral(m,0,&next) && calls==0 && p.config.kind==1);
    strcpy(next.image_path,"storage.img");
    assert(!launcher_model_set_peripheral(m,0,&next) && calls==1);
    assert(p.config.kind==1 && !p.config.image_path[0] && strstr(p.error,"in use"));
    assert(launcher_model_can_launch(m)); /* failed edit does not break old mount */
    p.ready=0;assert(!launcher_model_can_launch(m)); /* saved missing image */
    apply_accepted=1;assert(launcher_model_set_peripheral(m,0,&next));
    assert(calls==2 && p.ready && !p.error[0] && p.config.kind==2 && p.config.read_only);
    assert(!strcmp(p.config.image_path,"storage.img") && launcher_model_can_launch(m));
    next.kind=9;assert(!launcher_model_set_peripheral(m,0,&next) && calls==2);
    assert(!launcher_model_set_peripheral(m,1,&next));
    /* A failed system import must retain the installed boot, identity and
     * launchability; the completion hook runs only after a successful join. */
    m->system_media_title="System files";
    m->prepare_disc_cb=import_system;m->system_media_imported=imported;
    strcpy(m->rom_full,"working-boot.app");mark_ui();
    launcher_model_start_prepare_disc(m,"owned-system-source");
    assert(!strcmp(m->rom_full,"working-boot.app"));wait_import(m);
    assert(!strcmp(m->rom_full,"working-boot.app") && !import_notified);
    assert(strstr(m->setup_error,"Missing required") && launcher_model_can_launch(m));
    import_ok=1;launcher_model_start_prepare_disc(m,"owned-system-source");wait_import(m);
    assert(import_notified==1 && !strcmp(m->rom_full,"peripheral-import-boot.app"));
    assert(!m->setup_error[0] && launcher_model_can_launch(m));
    assert(!remove("peripheral-import-boot.app"));
    /* One keyboard: a player's Input or the slot. Without keyboard_kind a slot has no part in it. */
    m->player_count=2;m->combined_input_supported=1;next.image_path[0]=0;next.read_only=0;
    next.kind=1;assert(launcher_model_set_peripheral(m,0,&next));launcher_model_set_source(m,0,1,0,NULL,NULL);
    assert(m->s.player_src[0]==1 && p.config.kind==1);
    p.keyboard_kind=1;
    /* The Wii: whoever picks it has it, and a slot that lost it stays disconnected. */
    m->profile=launcher_system_by_id("wii");
    calls=0;keep_player_keyboard(m);assert(calls==1 && m->s.player_src[0]==1 && !p.config.kind && !p.keyboard_waits);
    keep_player_keyboard(m);assert(calls==1);
    launcher_model_set_source(m,0,0,0,NULL,NULL);assert(calls==1 && !p.config.kind);
    assert(launcher_model_set_peripheral(m,0,&next) && p.config.kind==1);
    launcher_model_set_source(m,1,1,0,NULL,NULL);assert(m->s.player_src[1]==1 && !p.config.kind && !p.keyboard_waits);
    assert(launcher_model_set_peripheral(m,0,&next) && p.config.kind==1 && !m->s.player_src[1]);
    launcher_model_cycle_player_src(m,0);assert(m->s.player_src[0]==1 && !p.config.kind);
    launcher_model_cycle_player_src(m,0);assert(m->s.player_src[0]==2 && !p.config.kind);
    launcher_model_set_source(m,0,1,0,NULL,NULL);
    /* The Wii U: the same, and the slot has it back when the last player gives it up. */
    m->profile=launcher_system_by_id("wiiu");assert(m->profile->keyboard_returns);
    assert(launcher_model_set_peripheral(m,0,&next) && p.config.kind==1 && !m->s.player_src[0]);
    /* Both had it when the launcher opened: the player keeps it. */
    m->s.player_src[0]=1;calls=0;keep_player_keyboard(m);assert(calls==1 && m->s.player_src[0]==1 && !p.config.kind && p.keyboard_waits);
    keep_player_keyboard(m);assert(calls==1);
    /* A host that kept the wait opens with it: back as soon as nobody plays with the keyboard. */
    m->s.player_src[0]=0;keep_player_keyboard(m);assert(p.config.kind==1 && !p.keyboard_waits);
    /* Picked in the slot: every player who has it lets go, and whoever has a gamepad too keeps that. */
    launcher_model_set_source(m,0,1,0,NULL,NULL);
    launcher_model_set_source(m,1,RECOMP_LAUNCHER_SRC_BOTH,7,"Pad","guid");assert(!p.config.kind);
    assert(launcher_model_set_peripheral(m,0,&next) && p.config.kind==1 && !p.keyboard_waits);
    assert(m->s.player_src[0]==0 && m->s.player_src[1]==2 && m->player_pad_id[1]==7 && !strcmp(m->s.player_gamepad_guid[1],"guid"));
    /* Picked by a player, in each way: the slot lets go, and has it back when the last one gives it up. */
    launcher_model_set_source(m,0,1,0,NULL,NULL);assert(!p.config.kind && p.keyboard_waits);
    launcher_model_set_source(m,1,RECOMP_LAUNCHER_SRC_BOTH,0,NULL,NULL);launcher_model_set_source(m,0,0,0,NULL,NULL);assert(!p.config.kind);
    launcher_model_set_source(m,1,2,7,"Pad","guid");assert(p.config.kind==1 && !p.keyboard_waits);
    launcher_model_cycle_player_src(m,0);assert(m->s.player_src[0]==1 && !p.config.kind);
    launcher_model_cycle_player_src(m,0);assert(m->s.player_src[0]==2 && p.config.kind==1);
    m->has_default_settings=true;memset(&m->default_settings,0,sizeof m->default_settings);m->default_settings.player_src[0]=1;
    launcher_model_restore_defaults(m);assert(m->s.player_src[0]==1 && !p.config.kind && p.keyboard_waits);
    /* Disconnected by somebody: it stays so. */
    next.kind=0;assert(launcher_model_set_peripheral(m,0,&next) && !p.keyboard_waits);
    launcher_model_set_source(m,0,0,0,NULL,NULL);assert(!p.config.kind);
    /* The host cannot let go of it: the player keeps the Input he had, and the slot says why. */
    next.kind=1;assert(launcher_model_set_peripheral(m,0,&next));launcher_model_set_source(m,0,2,7,"Pad","guid");
    apply_accepted=0;launcher_model_set_source(m,0,1,0,NULL,NULL);
    assert(m->s.player_src[0]==2 && p.config.kind==1 && strstr(p.error,"in use") && !p.keyboard_waits);
    /* A conflict from before that it cannot let go of leaves the player without one. */
    m->s.player_src[0]=1;keep_player_keyboard(m);assert(!m->s.player_src[0] && p.config.kind==1);
    free(m);return 0;
}
