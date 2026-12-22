#include <string.h>
#include "launcher_model.h"
#include <stdio.h>
#include <stdlib.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x); exit(1); } } while (0)
void launcher_binds_set_zapper(int mouse_enabled,int crosshair) { (void)mouse_enabled; (void)crosshair; }
static int seated, rollback, input_delay, policy_active;
static int actual_seated(void* ctx) { (void)ctx; return seated; }
static int actual_rollback(void* ctx) { (void)ctx; return rollback; }
static int actual_delay(void* ctx) { (void)ctx; return input_delay; }
static int account, connects;
static int actual_account(void* ctx) { (void)ctx; return account; }
static int actual_connect(void* ctx) { (void)ctx; return ++connects; }
static void policy_changed(int active) { policy_active=active; }

static void resumed_room_modes(void) {
    RecompLauncherCNetplayCallbacks callbacks={0};
    RecompLauncherCGameInfo game={0};
    RecompLauncherCSettings settings={0};
    LauncherModel model;
    callbacks.in_lobby=actual_seated;
    callbacks.rollback_get=actual_rollback;
    callbacks.input_delay_get=actual_delay;
    callbacks.account_state=actual_account;callbacks.connect=actual_connect;
    game.name="Resume test";game.netplay_supported=1;game.netplay=&callbacks;
    game.netplay_mode_changed=policy_changed;
    game.resume_netplay_room=1;game.resume_netplay_endpoint="127.0.0.1:7777";
    seated=1;rollback=0;input_delay=3;policy_active=0;
    launcher_model_init(&model,&settings,&game,"");
    CHECK(model.view==LNG_VIEW_NETPLAY && model.netplay_mode==1);
    CHECK(model.netplay_local_room && !strcmp(model.netplay_host_endpoint,"127.0.0.1:7777"));
    CHECK(!model.netplay_rollback && model.netplay_lobby_input_delay==3 && policy_active==1);
    CHECK(!model.s.netplay_launch.enabled); /* Restoring a seat never starts it. */
    /* The frame may enter the room and return to its browser without losing
     * LAN mode; only returning to Dashboard ends the netplay view policy. */
    launcher_model_set_view(&model,LNG_VIEW_LOBBY);
    launcher_model_set_view(&model,LNG_VIEW_NETPLAY);
    CHECK(model.netplay_mode==1 && policy_active==1);
    launcher_model_set_view(&model,LNG_VIEW_DASHBOARD);
    CHECK(policy_active==0);

    game.resume_netplay_endpoint=NULL;rollback=1;input_delay=7;
    launcher_model_init(&model,&settings,&game,"");
    CHECK(model.view==LNG_VIEW_NETPLAY && model.netplay_mode==2);
    CHECK(!model.netplay_local_room && !model.netplay_host_endpoint[0]);
    CHECK(model.netplay_rollback && model.netplay_lobby_input_delay==7);
    CHECK(!model.s.netplay_launch.enabled);
    game.resume_netplay_endpoint="";
    launcher_model_init(&model,&settings,&game,"");
    CHECK(model.netplay_mode==2 && !model.netplay_local_room);

    /* A stale endpoint hint cannot manufacture membership or choose a mode
     * for an ordinary fresh unseated launcher. */
    seated=0;game.resume_netplay_room=0;game.resume_netplay_endpoint="127.0.0.1:7777";
    launcher_model_init(&model,&settings,&game,"");
    CHECK(model.view==LNG_VIEW_DASHBOARD && model.netplay_mode==0);
    CHECK(!model.netplay_local_room && !model.netplay_host_endpoint[0]);
    CHECK(!model.s.netplay_launch.enabled);
    /* A requested soft return whose seat disappeared also has no LAN room. */
    game.resume_netplay_room=1;
    launcher_model_init(&model,&settings,&game,"");
    CHECK(model.view==LNG_VIEW_NETPLAY && model.netplay_mode==1);
    CHECK(!model.netplay_local_room && !model.netplay_host_endpoint[0]);
    CHECK(!launcher_model_netplay_needs_signin(&model));

    /* No LAN address: back to the online list, which needs an account. */
    game.resume_netplay_endpoint=NULL;account=RECOMP_LAUNCHER_ACCOUNT_GUEST;
    launcher_model_init(&model,&settings,&game,"");
    CHECK(model.view==LNG_VIEW_NETPLAY && model.netplay_mode==2);
    CHECK(launcher_model_netplay_needs_signin(&model));
    account=RECOMP_LAUNCHER_ACCOUNT_SIGNED_IN;
    CHECK(!launcher_model_netplay_needs_signin(&model));
    /* Seated online before the sign-in has answered: stay in the room. */
    seated=1;account=RECOMP_LAUNCHER_ACCOUNT_WAITING;
    launcher_model_init(&model,&settings,&game,"");
    CHECK(model.netplay_mode==2 && !launcher_model_netplay_needs_signin(&model));
    seated=0;
    CHECK(launcher_model_netplay_needs_signin(&model));
    /* A backend without an online half has only LAN. */
    callbacks.connect=NULL;
    launcher_model_init(&model,&settings,&game,"");
    CHECK(model.netplay_mode==1 && !launcher_model_netplay_needs_signin(&model));
    CHECK(!connects);
}
int main(void) {
    static const char* const views[]={"Native","16:9","21:9","32:9","Adaptive"};
    RecompLauncherCNetplayCallbacks callbacks={0};
    RecompLauncherCGameInfo game={0};
    RecompLauncherCSettings settings={0};
    LauncherModel model;
    game.name="View test"; game.netplay_supported=1; game.netplay=&callbacks;
    game.netplay_view_labels=views; game.num_netplay_view_labels=5;
    settings.netplay_view_index=4;
    settings.adaptive_view=1;
    game.adaptive_view_supported=1;
    launcher_model_init(&model,&settings,&game,"");
    CHECK(model.num_netplay_view_labels==5 && model.s.netplay_view_index==4);
    CHECK(model.s.adaptive_view==1);
    // An old saved adaptive choice becomes native when the game withdraws
    // authorization, without changing the single-player adaptive preference.
    game.num_netplay_view_labels=4;
    launcher_model_init(&model,&settings,&game,"");
    CHECK(model.num_netplay_view_labels==4 && model.s.netplay_view_index==0);
    CHECK(model.s.adaptive_view==1);
    game.netplay_supported=0;
    launcher_model_init(&model,&settings,&game,"");
    CHECK(model.num_netplay_view_labels==0 && model.s.netplay_view_index==0);
    /* Host-relay error text: ICE wording never advises port forwarding, legacy
     * relay_unavailable keeps it, unrelated errors are not claimed. */
    {
        const char* t;
        t=launcher_model_relay_error_text("ice_not_connected",true);
        CHECK(t && strstr(t,"connection to the host") && !strstr(t,"forward"));
        t=launcher_model_relay_error_text("host_relay_unproven",true);
        CHECK(t && strstr(t,"proven") && !strstr(t,"forward"));
        t=launcher_model_relay_error_text("host_relay_spectators",true);
        CHECK(t && strstr(t,"spectators"));
        t=launcher_model_relay_error_text("relay_unavailable",false);
        CHECK(t && strstr(t,"port forwarding"));
        t=launcher_model_relay_error_text("relay_unavailable",true);
        CHECK(t && !strstr(t,"forward"));
        CHECK(!launcher_model_relay_error_text("need_players",true));
        CHECK(!launcher_model_relay_error_text("",true));
        CHECK(!launcher_model_relay_error_text(NULL,true));
    }
    resumed_room_modes();
    return 0;
}
