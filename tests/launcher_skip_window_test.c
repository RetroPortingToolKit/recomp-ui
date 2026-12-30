/* A game started without the launcher window keeps its camera zoom controls. */
#ifndef SDL_MAIN_HANDLED
#define SDL_MAIN_HANDLED
#endif
#include "recomp_launcher.h"
#include "recomp_camera.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    RecompLauncherCSettings settings;
    RecompLauncherCGameInfo game;
    memset(&settings,0,sizeof(settings));memset(&game,0,sizeof(game));
    game.name="Skip window";game.config_path="skip-window-test.ini";
    game.camera_zoom_feature="seamless-world";game.camera_zoom_pixel_base=3;

    /* The remembered zoom, written by an earlier session: level 5 is 6x. */
    remove("config.ini.camera");
    FILE *saved=fopen("skip-window-test.ini.camera","w");assert(saved);
    fputs("1 0 1 5\npad:106,key:46,wheel:up\npad:107,key:45,wheel:down\npad:104,key:39,mouse:2\n",saved);
    fclose(saved);

    assert(recomp_camera_update(0,3)==3);       /* nothing is set up yet */
    recomp_launcher_skip_window(&settings,&game);
    assert(recomp_camera_update(0,3)==6);

    /* No config path means config.ini, as for every other launcher setting. */
    assert(rename("skip-window-test.ini.camera","config.ini.camera")==0);
    game.config_path=NULL;
    recomp_launcher_skip_window(&settings,&game);
    assert(recomp_camera_update(0,3)==6);

    /* A game without camera zoom stays at its own scale. */
    game.camera_zoom_feature=NULL;
    recomp_launcher_skip_window(&settings,&game);
    assert(recomp_camera_update(0,3)==3);
    recomp_launcher_skip_window(&settings,NULL);
    recomp_launcher_skip_window(NULL,&game);

    remove("config.ini.camera");
    puts("skipped launcher window keeps camera zoom");
    return 0;
}
