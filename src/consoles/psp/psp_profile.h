// SPDX-License-Identifier: MIT
// PSP identity and capability composition for the shared recomp-ui SystemProfile.
#ifndef RUI_CONSOLE_PSP_PROFILE_H
#define RUI_CONSOLE_PSP_PROFILE_H
#include "launcher_system_types.h"
static const ButtonDef kPspButtons[] = {
    {"Up",0},{"Right",1},{"Down",2},{"Left",3},{"Triangle",4},{"Circle",5},
    {"Cross",6},{"Square",7},{"L",8},{"R",9},{"Start",10},{"Select",11},
};
static const char* const kPspFiles[]={"*.iso","*.prx"};
static const char* const kPspDashboard[]={"game","controller",NULL};
// The host reads the renderer and nothing else of the DISPLAY card, so the card has only that row, and is not there
// when the host offers no renderers (GameInfo.renderer_ids).
static const char* const kPspSettings[]={"video","system","audio",NULL};
static const char* const kPspController[]={"controller_config",NULL};
static const SystemProfile kSystemProfilePsp={
    "psp","PSP","psp","Game / VSH",{kPspButtons,12,"pad_psp.png",NULL,NULL,1,0},
    {SAVE_FOLDER,1,NULL}, // the Save row, once the host names its save folder
    {0,0,0,0, 1,0,0,0,0,0,0,0,0,0,0,0, 0,0, 1,1,1,
     "The graphics system that draws the game. The first one is right for most PCs."},
    {1,NULL,1}, 0,
    kPspDashboard,kPspSettings,kPspController,NULL,0,
    {kPspFiles,2,"PSP ISO / VSH module"},NULL,1,"",NULL,
};
static inline int launcher_console_is_psp(const char* name){return lps_streq_ci(name,"psp");}
static inline void launcher_profile_apply_psp(RecompLauncherCGameInfo* gi){
    gi->theme="psp";gi->platform="PSP";gi->rom_noun="Game / VSH";gi->num_players=1;
}
#endif
