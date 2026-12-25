#include "registry.h"
#include "string.h"
#include "apps/Casefiles.h"
#include "apps/CLStudio.h"
#include "apps/DOOM.h"
#include "apps/Gawrculator.h"
#include "apps/Novella.h"
#include "apps/Pebbleshell.h"
#include "apps/Preferences.h"
#include "apps/Reaper.h"
#include "apps/SBG.h"
#include "apps/WAHtercolour.h"
#include "apps/manechan.h"

extern void launch_Baetracer_d(void);
static void launch_Prefs_d(void) { launch_prefs(NULL); }
static void launch_Casefiles_d(void) { launch_Casefiles(NULL); }
static void launch_Novella_d(void) { launch_Novella(NULL, 0); }
static void launch_WAH_d(void) { launch_WAHtercolour(NULL); }
static void launch_CLS_d(void) { launch_CLStudio(NULL); }

const AppDef app_registry[] = {
    { "prefs", NULL, "SYSTEM/prf-ic.bmp", launch_Prefs_d, "sysprefs" },
    { "pbsh", NULL, "SYSTEM/peb-ic.bmp", launch_pbsh, "pbsh" },
    { "casefiles", NULL, "SYSTEM/ame-ic.bmp", launch_Casefiles_d, "Casefiles" },
    { "gura", NULL, "SYSTEM/gur-ic.bmp", launch_Gawrculator, "gawrculator" },
    { "wah", NULL, "SYSTEM/wah-ic.bmp", launch_WAH_d, "WAHtercolour" },
    { "novella", NULL, "SYSTEM/nov-ic.bmp", launch_Novella_d, "Novella" },
    { "doom", NULL, "SYSTEM/rao-ic.bmp", launch_DOOM, "Doom" },
    { "shoebox", NULL, "SYSTEM/ggq-ic.bmp", launch_SBG, "ShoeboxGames" },
    { "calli", NULL, "SYSTEM/mor-ic.bmp", launch_reaper, "Reaper Browser" },
    { "cls", NULL, "SYSTEM/iry-ic.bmp", launch_CLS_d, "CL Studio" },
    { "bae", NULL, "SYSTEM/bae-ic.bmp", launch_Baetracer_d, "Baetracer" },
    { "GEMmchan", "mane-chan", NULL, launch_GEMmChan, "GEMm-chan" }
};

const size_t app_count = sizeof(app_registry) / sizeof(app_registry[0]);

size_t len_app_ic(void) {
    size_t count = 0;
    for (size_t i = 0; i < app_count; i++) {
        if (app_registry[i].path) count++;
    }
    return count;
}

const AppDef* loc_app_ic(size_t index) {
    for (size_t i = 0; i < app_count; i++) {
        if (app_registry[i].path) {
            if (index == 0) return &app_registry[i];
            index--;
        }
    }
    return NULL;
}

BOOL launch_cmd_app(const char* cmd) {
    if (!cmd) return FALSE;

    for (size_t i = 0; i < app_count; i++) {
        const AppDef* app = &app_registry[i];
        if (app->cmd &&
            (strcmp(cmd, app->cmd) == 0 || (app->cmd_sec && strcmp(cmd, app->cmd_sec) == 0))) {
            app->launch();
            return TRUE;
        }
    }

    return FALSE;
}