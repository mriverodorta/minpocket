// SPDX-License-Identifier: GPL-2.0-only
#define _POSIX_C_SOURCE 200809L
#include "../../sdk/include/minpocket.h"
#include "view.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static uint32_t pixels[MP_WIDTH * MP_HEIGHT];

static void capture(struct input_view_context *view,const struct input_state *state,
                    const char *directory,const char *name)
{
    assert(!input_draw(view,state,pixels));
    char path[512];
    int length = snprintf(path,sizeof path,"%s/%s.ppm",directory,name);
    assert(length > 0 && (size_t)length < sizeof path);
    FILE *out = fopen(path,"wb");
    assert(out);
    fprintf(out,"P6\n%u %u\n255\n",MP_WIDTH,MP_HEIGHT);
    for (size_t i = 0; i < sizeof pixels/sizeof *pixels; ++i) {
        fputc(pixels[i] >> 16 & 255,out);
        fputc(pixels[i] >> 8 & 255,out);
        fputc(pixels[i] & 255,out);
    }
    assert(!fclose(out));
}

static bool key(struct input_state *state,int code,uint64_t time,int config)
{
    bool quit = input_event(state,EV_KEY,code,1,time,config);
    input_event(state,EV_KEY,code,0,time,config);
    return quit;
}

static void sample(struct input_state *state,int x,int y,uint64_t time)
{
    input_event(state,EV_ABS,ABS_X,x,time,-1);
    input_event(state,EV_ABS,ABS_Y,y,time,-1);
}

int main(int argc,char **argv)
{
    assert(argc == 2);
    char scratch[] = "/tmp/minpocket-input-preview.XXXXXX";
    assert(mkdtemp(scratch));
    int config = open(scratch,O_RDONLY|O_DIRECTORY|O_CLOEXEC);
    assert(config >= 0);
    struct input_view_context *view = input_view_open();
    assert(view);
    struct input_state state;
    input_init(&state,config);
    assert(!state.calibrated);
    assert(!key(&state,BTN_TR,0,config) && state.view == CONTROLLER);
    assert(!key(&state,BTN_TL,1,config) && state.view == CONTROLLER);
    assert(!key(&state,BTN_WEST,5,config) && state.view == ADJUST);
    assert(!key(&state,BTN_EAST,10,config) && state.step == REVIEW);
    assert(!key(&state,BTN_SOUTH,15,config) && state.view == CONTROLLER);
    sample(&state,745,703,25);
    assert(!key(&state,BTN_EAST,30,config) && state.capture);
    assert(!input_event(&state,EV_KEY,BTN_NORTH,1,35,config));
    assert(!input_event(&state,EV_KEY,BTN_TR,1,40,config));
    assert(!input_event(&state,EV_KEY,KEY_UP,1,41,config));
    capture(view,&state,argv[1],"controller-test");
    assert(!input_event(&state,EV_KEY,KEY_UP,0,42,config));
    assert(!input_event(&state,EV_KEY,BTN_NORTH,0,43,config));
    assert(!input_event(&state,EV_KEY,BTN_TR,0,44,config));
    assert(!input_event(&state,EV_KEY,BTN_SELECT,1,45,config));
    assert(!input_event(&state,EV_KEY,BTN_START,1,50,config));
    assert(!state.capture && state.exit_latch);
    assert(!input_event(&state,EV_KEY,BTN_START,0,55,config));
    assert(!input_event(&state,EV_KEY,BTN_SELECT,0,60,config));
    for (unsigned i = 0; i < 38; ++i) {
        double t = i * 0.17453293;
        sample(&state,720 + (int)(171*cos(t)),716 + (int)(171*sin(t)),100+i);
    }
    sample(&state,745,703,180);
    assert(state.trail_count > 75);
    capture(view,&state,argv[1],"controller");
    assert(!key(&state,BTN_NORTH,210,config) && !state.trail_count);
    assert(!key(&state,BTN_WEST,215,config) && state.view == ADJUST);
    assert(!key(&state,BTN_EAST,220,config) && state.step == CENTER);
    for (unsigned i = 0; i <= INPUT_CENTER_MS; i += 50)
        input_tick(&state,220+i);
    assert(state.step == SWEEP);
    assert(!key(&state,BTN_EAST,1480,config) && state.step == SWEEP);
    sample(&state,552,550,1500);
    sample(&state,889,881,1530);
    sample(&state,745,703,1550);
    assert(!key(&state,BTN_EAST,1600,config) && state.step == REVIEW);
    assert(!key(&state,KEY_RIGHT,1650,config));
    assert(mp_stick_correct(&state.draft,0,745) == 720);
    assert(mp_stick_correct(&state.draft,1,703) == 716);
    assert(mp_stick_correct(&state.draft,0,740) == 720);
    assert(mp_stick_correct(&state.draft,0,552) == 540);
    assert(mp_stick_correct(&state.draft,0,889) == 900);
    capture(view,&state,argv[1],"adjust");
    assert(!key(&state,BTN_START,1700,config) && state.calibrated);
    struct input_state restarted;
    input_init(&restarted,config);
    assert(restarted.calibrated && restarted.saved.axis[0].center == 745);
    int previous = mp_stick_min[0];
    for (int raw = 540; raw <= 900; ++raw) {
        int corrected = mp_stick_correct(&restarted.saved,0,raw);
        assert(previous <= corrected);
        previous = corrected;
    }
    assert(!key(&state,BTN_NORTH,1750,config));
    assert(!key(&state,BTN_SOUTH,1800,config) && state.view == CONTROLLER);
    assert(state.draft.axis[0].center == 745);
    capture(view,&state,argv[1],"controller-calibrated");
    assert(!key(&state,BTN_WEST,1825,config) && state.view == ADJUST);
    assert(!key(&state,BTN_NORTH,1830,config));
    assert(!key(&state,BTN_START,1840,config) && !state.calibrated);
    input_init(&restarted,config);
    assert(!restarted.calibrated && restarted.saved.axis[0].center == 720);
    assert(!key(&state,BTN_SOUTH,1845,config) && state.view == CONTROLLER);
    assert(key(&state,BTN_SOUTH,1850,config));
    input_view_close(view);
    close(config);
    assert(!rmdir(scratch));
    puts("Input+ controller capture, diagnostics, calibration and persistence verified");
    return 0;
}
