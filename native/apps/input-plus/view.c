// SPDX-License-Identifier: GPL-2.0-only
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunknown-pragmas"
#include "../../sdk/include/minpocket-controls.h"
#include "../../sdk/include/minpocket-document.h"
#pragma GCC diagnostic pop
#include "../../button-prompts.h"
#include "../../button-prompts-extended.h"
#include "../../sdk/include/minpocket.h"
#include "../../ui.h"
#include "view.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STORM mp_ui_clay_color(MP_TC_BACKGROUND)
#define PANEL mp_ui_clay_color(MP_TC_PANEL)
#define ACCENT mp_ui_clay_color(MP_TC_ACCENT)
#define TEXT mp_ui_clay_color(MP_TC_TEXT)
#define MUTED mp_ui_clay_color(MP_TC_MUTED)
#define BORDER mp_ui_clay_color(MP_TC_BORDER)
#define FIXED(n) CLAY_SIZING_FIXED(n)
#define GROW CLAY_SIZING_GROW(0)
#define REDUCE(n, lower, upper) ((n) < (lower) ? (lower) : (n) > (upper) ? (upper) : (n))

struct input_view_context {mp_ui_document *document;};
enum diagram { CONTROLS,CORRECTED };
static enum diagram diagrams[]={CONTROLS,CORRECTED};
struct input_view_context *input_view_open(void){struct input_view_context *c=calloc(1,sizeof *c);if(c)c->document=mp_ui_document_create(160,256);if(c&&!c->document){free(c);c=NULL;}return c;}
void input_view_close(struct input_view_context *c){if(c){mp_ui_document_destroy(c->document);free(c);}}
static void label(const char *text, unsigned size, Clay_Color ink)
{
    CLAY_TEXT(((Clay_String){.length = (int32_t)strlen(text), .chars = text}),
              CLAY_TEXT_CONFIG({.fontSize = size, .textColor = ink, .wrapMode = CLAY_TEXT_WRAP_NONE}));
}

static void diagram(enum diagram kind)
{
    CLAY({.layout={.sizing={GROW,GROW}},.custom={.customData=&diagrams[kind]}}) {}
}

static void rectangle(const struct mp_font_surface *out, int x, int y, unsigned w, unsigned h, uint32_t ink)
{
    mp_ui_fill(out, (struct mp_ui_rect){x,y,w,h}, ink);
}

static void frame(const struct mp_font_surface *out, int x, int y, int w, int h, uint32_t ink)
{
    rectangle(out,x,y,w,1,ink);
    rectangle(out,x,y+h-1,w,1,ink);
    rectangle(out,x,y,1,h,ink);
    rectangle(out,x+w-1,y,1,h,ink);
}

static void circle(const struct mp_font_surface *out, int x, int y, int radius, uint32_t ink)
{
    int a = radius, b = 0, error = 1 - radius;
    while (a >= b) {
        const int dx[] = {a,b,-b,-a,-a,-b,b,a};
        const int dy[] = {b,a,a,b,-b,-a,-a,-b};
        for (unsigned i = 0; i < sizeof dx / sizeof *dx; ++i)
            rectangle(out,x+dx[i],y+dy[i],1,1,ink);
        ++b;
        if (error < 0)
            error += 2*b+1;
        else
            error += 2*(b- --a)+1;
    }
}

static int plot_axis(const struct mp_stick_profile *profile, unsigned axis, int raw)
{
    int corrected = input_percent(axis,mp_stick_correct(profile,axis,raw));
    return REDUCE(corrected,-100,100);
}

static void plot(const struct mp_font_surface *out, const struct input_state *s,
                 const struct mp_stick_profile *profile, bool trail,
                 int x, int y, int w, int h)
{
    int radius = (w < h ? w : h) / 2 - 13;
    int cx = x + w/2, cy = y + h/2;
    const uint32_t line = mp_theme_color(MP_TC_GRAPH_LINE), trace = mp_theme_color(MP_TC_GRAPH_TRACE), point = mp_theme_color(MP_TC_ACCENT);
    frame(out,cx-radius,cy-radius,2*radius+1,2*radius+1,line);
    rectangle(out,cx-radius,cy,2*radius+1,1,line);
    rectangle(out,cx,cy-radius,1,2*radius+1,line);
    circle(out,cx,cy,radius,line);
    if (!profile || !s->seen[0] || !s->seen[1])
        return;
    if (trail) {
        for (unsigned i = 0; i < s->trail_count; ++i) {
            unsigned index = (s->trail_next + INPUT_TRAIL - s->trail_count + i) % INPUT_TRAIL;
            const struct input_point *p = &s->trail[index];
            int dx = plot_axis(profile,0,p->x) * radius / 100;
            int dy = plot_axis(profile,1,p->y) * radius / 100;
            rectangle(out,cx+dx-1,cy+dy-1,3,3,trace);
        }
    }
    int px = plot_axis(profile,0,s->raw[0]) * radius / 100;
    int py = plot_axis(profile,1,s->raw[1]) * radius / 100;
    rectangle(out,cx+px-3,cy+py-3,7,7,point);
}

/* Stepped corners keep the case and button profiles on the pixel grid. */
static void chamfer(const struct mp_font_surface *out, int x, int y, int w, int h,
                    int cut, uint32_t ink)
{
    rectangle(out,x,y+cut,w,h-2*cut,ink);
    for (int i=0; i<cut; ++i) {
        int inset = cut-i;
        rectangle(out,x+inset,y+i,w-2*inset,1,ink);
        rectangle(out,x+inset,y+h-1-i,w-2*inset,1,ink);
    }
}

static void disc(const struct mp_font_surface *out, int x, int y, int radius, uint32_t ink)
{
    int span = radius;
    for (int row=0; row<=radius; ++row) {
        while (span*span+row*row > radius*radius)
            --span;
        rectangle(out,x-span,y+row,2*span+1,1,ink);
        if (row)
            rectangle(out,x-span,y-row,2*span+1,1,ink);
    }
}

static void centered_text(const struct mp_font_surface *out, int x, int y,
                          unsigned size, const char *text, uint32_t ink)
{
    mp_font_draw_px(out,x-(int)mp_font_width_px(text,size)/2,y,size,text,ink);
}

static void case_key(const struct mp_font_surface *out, int x, int y, int w, int h,
                     const char *name, bool held, bool system)
{
    const uint32_t edge = held ? mp_theme_color(MP_TC_ACCENT) : mp_theme_color(MP_TC_GRAPH_LINE);
    const uint32_t ink = held ? mp_theme_color(MP_TC_ACCENT) : system ? mp_theme_color(MP_TC_MUTED) : mp_theme_color(MP_TC_TEXT);
    chamfer(out,x,y,w,h,6,edge);
    chamfer(out,x+2,y+2,w-4,h-4,5,held ? mp_theme_color(MP_TC_SELECTED) : mp_theme_color(MP_TC_BACKGROUND));
    centered_text(out,x+w/2,y+(h-14)/2,14,name,ink);
}

static void face_key(const struct mp_font_surface *out, int x, int y, const char *name, bool held)
{
    disc(out,x,y,20,held ? mp_theme_color(MP_TC_ACCENT) : mp_theme_color(MP_TC_BORDER));
    disc(out,x,y,18,held ? mp_theme_color(MP_TC_SELECTED) : mp_theme_color(MP_TC_BACKGROUND));
    centered_text(out,x,y-9,18,name,held ? mp_theme_color(MP_TC_ACCENT) : mp_theme_color(MP_TC_TEXT));
}

static void dpad(const struct mp_font_surface *out, const struct input_state *s, int x, int y)
{
    disc(out,x,y,63,mp_theme_color(MP_TC_GRAPH_LINE));
    disc(out,x,y,61,mp_theme_color(MP_TC_SURFACE));
    chamfer(out,x-17,y-55,34,111,5,mp_theme_color(MP_TC_BORDER));
    chamfer(out,x-55,y-17,111,34,5,mp_theme_color(MP_TC_BORDER));
    chamfer(out,x-15,y-53,30,107,4,mp_theme_color(MP_TC_INPUT_BG));
    chamfer(out,x-53,y-15,107,30,4,mp_theme_color(MP_TC_INPUT_BG));
    if (s->down[KEY_UP])
        chamfer(out,x-15,y-53,30,35,4,mp_theme_color(MP_TC_ACCENT));
    if (s->down[KEY_DOWN])
        chamfer(out,x-15,y+19,30,35,4,mp_theme_color(MP_TC_ACCENT));
    if (s->down[KEY_LEFT])
        chamfer(out,x-53,y-15,35,30,4,mp_theme_color(MP_TC_ACCENT));
    if (s->down[KEY_RIGHT])
        chamfer(out,x+19,y-15,35,30,4,mp_theme_color(MP_TC_ACCENT));
}

static void stick(const struct mp_font_surface *out, const struct input_state *s, int x, int y)
{
    bool exists = s->seen[0] && s->seen[1];
    bool pressed = s->down[BTN_THUMBL];
    int dx = exists ? plot_axis(&s->saved,0,s->raw[0])*13/100 : 0;
    int dy = exists ? plot_axis(&s->saved,1,s->raw[1])*13/100 : 0;
    disc(out,x,y,50,pressed ? mp_theme_color(MP_TC_ACCENT) : mp_theme_color(MP_TC_BORDER));
    disc(out,x,y,48,mp_theme_color(MP_TC_RECESS));
    disc(out,x+dx,y+dy,32,exists ? mp_theme_color(MP_TC_TITLE) : mp_theme_color(MP_TC_GRAPH_LINE));
    disc(out,x+dx,y+dy,29,pressed ? mp_theme_color(MP_TC_SELECTED) : mp_theme_color(MP_TC_INPUT_BG));
    centered_text(out,x+dx,y+dy-8,16,"L3",pressed ? mp_theme_color(MP_TC_ACCENT) : mp_theme_color(MP_TC_TEXT));
}

static void controller(const struct mp_font_surface *out, const struct input_state *s,
                       int x, int y, int width, int height)
{
    /* Front and top-edge positions follow MiniLoong's Pocket 1 control diagram. */
    x += (width - 800) / 2;
    y += (height - 408) / 2;

    chamfer(out,x,y+37,800,370,46,mp_theme_color(MP_TC_GRAPH_LINE));
    chamfer(out,x+3,y+40,794,364,43,mp_theme_color(MP_TC_INPUT_BG));
    chamfer(out,x+172,y+51,452,341,11,mp_theme_color(MP_TC_BORDER));
    chamfer(out,x+175,y+54,446,335,9,mp_theme_color(MP_TC_SURFACE));
    chamfer(out,x+180,y+59,436,325,5,mp_theme_color(MP_TC_RECESS));

    case_key(out,x+19,y+1,134,23,"L2",s->down[BTN_TL2],false);
    case_key(out,x+647,y+1,134,23,"R2",s->down[BTN_TR2],false);
    case_key(out,x+19,y+23,134,23,"L1",s->down[BTN_TL],false);
    case_key(out,x+647,y+23,134,23,"R1",s->down[BTN_TR],false);
    case_key(out,x+205,y+23,92,23,"Power",false,true);
    case_key(out,x+310,y+23,75,23,"Vol -",s->down[KEY_VOLUMEDOWN],false);
    case_key(out,x+387,y+23,75,23,"Vol +",s->down[KEY_VOLUMEUP],false);

    dpad(out,s,x+92,y+131);
    stick(out,s,x+105,y+273);
    case_key(out,x+63,y+339,48,32,"M",false,true);
    face_key(out,x+709,y+92,"X",s->down[BTN_NORTH]);
    face_key(out,x+670,y+131,"Y",s->down[BTN_WEST]);
    face_key(out,x+748,y+131,"A",s->down[BTN_EAST]);
    face_key(out,x+709,y+170,"B",s->down[BTN_SOUTH]);
    case_key(out,x+649,y+223,58,28,"SEL",s->down[BTN_SELECT],false);
    case_key(out,x+649,y+274,58,28,"STA",s->down[BTN_START],false);
    for (int row=0; row<6; ++row)
        for (int col=0; col<=row; ++col)
            rectangle(out,x+754-col*10,y+323+row*10,5,5,mp_theme_color(MP_TC_RECESS));

    centered_text(out,x+398,y+76,18,"Stick position",mp_theme_color(MP_TC_ACCENT));
    plot(out,s,&s->saved,true,x+274,y+101,248,248);
    const char *state = !s->seen[0] || !s->seen[1] ? "Waiting for stick input" :
                        s->calibrated ? "Saved calibration" : "Default calibration";
    centered_text(out,x+398,y+355,15,state,mp_theme_color(MP_TC_MUTED));
}
static void custom(const mp_ui_canvas *canvas,mp_ui_bounds b,void *payload,uint32_t color,void *context)
{
 (void)color;const struct input_state *state=context;enum diagram kind=*(const enum diagram *)payload;
 struct mp_font_surface out={canvas->pixels,canvas->width,canvas->height,canvas->x_stride,canvas->y_stride};
 if(kind==CONTROLS)controller(&out,state,b.x,b.y,b.width,b.height);
 else plot(&out,state,mp_stick_valid(&state->draft)?&state->draft:NULL,false,b.x,b.y,b.width,b.height);
}
static void plot_panel(const char *title, enum diagram kind)
{
    CLAY({.layout={.sizing={GROW,GROW},.layoutDirection=CLAY_TOP_TO_BOTTOM,.childGap=5,
                   .padding=CLAY_PADDING_ALL(16)},.backgroundColor=PANEL}) {
        label(title,18,(Clay_Color)ACCENT);
        diagram(kind);
    }
}

#define LEGEND_A(label) {mp_ui_controls_confirm_glyph(),label,NULL}
#define LEGEND_B(label) {mp_ui_controls_back_glyph(),label,NULL}
#define LEGEND(key,label) {mp_icon_font_mp1_button_##key##_outline,label,NULL}
static void footer(const struct mp_font_surface *out, const struct input_state *s)
{
    const struct mp_button_legend controller_keys[] = {
        LEGEND(x,"Clear trail"),LEGEND(y,"Calibrate"),
        LEGEND_A("Test"),LEGEND_B("Exit")};
    const struct mp_button_legend adjust[] = {
        LEGEND_A("Capture center"),LEGEND(x,"Defaults"),LEGEND(start,"Save"),LEGEND_B("Back")};
    const struct mp_button_legend sweep[] = {LEGEND_A("Use range"),LEGEND_B("Back")};
    const struct mp_button_legend center[] = {LEGEND_B("Back")};
    const struct mp_button_legend capture[] = {
        {mp_icon_font_mp1_button_select_outline,"Exit test",mp_icon_font_mp1_button_start_outline}};
#define PAINT(items) mp_button_footer(out,items,sizeof items/sizeof *items,mp_theme_color(MP_TC_TEXT))
    if (s->capture)
        PAINT(capture);
    else if (s->view == ADJUST) {
        if (s->step == CENTER)
            PAINT(center);
        else if (s->step == SWEEP)
            PAINT(sweep);
        else
            PAINT(adjust);
    } else
        PAINT(controller_keys);
#undef PAINT
}

int input_draw(struct input_view_context *ctx, const struct input_state *s, uint32_t *pixels)
{
    char profile[100];
    bool available = s->seen[0] && s->seen[1];
    const char *guidance = "D-pad Left / Right adjusts the deadzone.";
    if (s->step == CENTER)
        guidance = "Release the stick. Measuring center...";
    else if (s->step == SWEEP)
        guidance = mp_ui_controls_policy().confirm_b?"Move the stick around its full edge, then press B.":"Move the stick around its full edge, then press A.";
    if (s->step == SWEEP) {
        unsigned directions = 0;
        for (unsigned i = 0; i < MP_STICK_AXES; ++i) {
            const struct mp_stick_axis *axis = &s->draft.axis[i];
            directions += axis->center - axis->min >= MP_STICK_MIN_TRAVEL;
            directions += axis->max - axis->center >= MP_STICK_MIN_TRAVEL;
        }
        snprintf(profile,sizeof profile,"Directions captured: %u / 4",directions);
    } else if (!available) {
        snprintf(profile,sizeof profile,"Waiting for stick input");
    } else {
        snprintf(profile,sizeof profile,"Center X %d / Y %d    Deadzone X %d / Y %d",
                 s->draft.axis[0].center,s->draft.axis[1].center,
                 s->draft.axis[0].deadzone,s->draft.axis[1].deadzone);
    }
    if(mp_ui_document_begin(ctx->document,MP_WIDTH,MP_HEIGHT))return -1;
    CLAY({.layout={.sizing={GROW,GROW},.layoutDirection=CLAY_TOP_TO_BOTTOM,.childGap=16,
                   .padding={38,38,57,76}},.backgroundColor=STORM}) {
        CLAY({.layout={.sizing={GROW,FIXED(40)}}}) {
            label(s->view == ADJUST ? "Calibrate stick" : "Input+",28,(Clay_Color)ACCENT);
        }
        if (s->view == CONTROLLER) {
            CLAY({.layout={.sizing={GROW,GROW},.layoutDirection=CLAY_TOP_TO_BOTTOM}}) {
                diagram(CONTROLS);
            }
            label(s->capture ? "Press Select and Start together to exit test."
                             : "Power and M are system controls.",16,(Clay_Color)MUTED);
        } else {
            label(guidance,17,(Clay_Color)TEXT);
            plot_panel(mp_stick_valid(&s->draft) ? "Corrected stick" : "Calibration pending",CORRECTED);
            label(profile,16,(Clay_Color)MUTED);
            if (s->message)
                label(s->message,16,(Clay_Color)ACCENT);
        }
    }
    mp_ui_canvas canvas={pixels,MP_WIDTH,MP_HEIGHT,1,MP_WIDTH};
    if(mp_ui_document_end(ctx->document,&canvas,custom,(void *)s))return -1;
    struct mp_font_surface out={pixels,MP_WIDTH,MP_HEIGHT,1,MP_WIDTH};
    footer(&out,s);
    return 0;
}
