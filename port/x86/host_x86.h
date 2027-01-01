/* port/x86/host_x86.h -- what a platform has to have for win_ui.c: the phone (android/native/host.c, picture.c, draw_game.c) or the headset (host.c, vr_game.c) */
#ifndef HOST_X86_H
#define HOST_X86_H
struct w2c_port;
int host_on(void);                                       /* a screen shows this run; 0: X86_SIZE */
void host_start(void);
void host_audio_stop(void);
void two_start(void);                                        /* x86/title.h */
int host_open(u32 title, u32 *w, u32 *h);
int host_event(u32 *m, u32 *w, u32 *l);                  /* the next window message */
u32 host_key(u32 vk);
void host_stay(int on);                                  /* on: others play along, the game goes on when nobody looks */
void host_menu(int on);                                  /* a menu to tap in is open */
uint32_t host_vk_letter(uint32_t vk, int shift);         /* win_ui.c: a key's letter on a US keyboard, 0: none */
void host_typing(int on);                                /* the game waits for something to be written */
void host_hold(int on);                                  /* the game hides the pointer and turns the camera with it */
uint32_t host_pointer(void);                             /* where it is now: x, y << 16 */
void host_warp(int x, int y);                            /* the game puts the pointer there */
void host_level(int on);                                 /* somebody is in a level: a finger may turn the camera */
void host_buttons(int on);                               /* the choice of a star: it wants a stick and A, a tap does nothing */
void host_shake(float strength, float seconds);           /* a gamepad shakes, 0 to 1 (phone only; the headset has xr_shake) */
void host_worker(void);                                  /* the calling thread helps with every picture */
void host_work(int64_t took, int64_t may);               /* the calling thread's work on one tick and what it should take, in ns: Android clocks its cores by it (phone only) */
void host_rest(void);                                    /* waits while the app is in the background, unless host_stay */
void host_show(u32 src, u32 w, u32 h, i32 stride, const i32 dst[4]);
/* only a desktop has these (linux/window.c): the game places its window itself */
#pragma weak host_frame
#pragma weak host_point
#pragma weak host_screen
void host_frame(int w, int h, int full); void host_point(int x, int y); int host_screen(int *w, int *h, int *hz);
int host_take(void *to, int w, int h);                  /* the next picture shown, B8G8R8A8 from the top down; 0: none came */
/* port_host.h's imports, as android/native/picture.c, or host_linux/port_sdl.c and host_frame/vr.c, have them: addresses in the program's memory */
typedef struct w2c_port *PortNone;
u32 w2c_port_present(PortNone, u32 src, u32 sw, u32 sh, u32 stride, u32 dx, u32 dy, u32 dw, u32 dh);
u32 w2c_port_gpu_ready(PortNone); u32 w2c_port_gpu_card_ok(PortNone); u32 w2c_port_gpu_draw(PortNone, u32 f); void w2c_port_gpu_read(PortNone, u32 fb, u32 cover);
u32 w2c_port_gpu_present(PortNone, u32 card); u32 w2c_port_gpu_settle(PortNone, u32 s); u32 w2c_port_gpu_compose(PortNone, u32 c); u32 w2c_port_gpu_show(PortNone, u32 s);
/* only the headset's */
u32 w2c_port_window_open(PortNone, u32 w, u32 h, u32 title); void w2c_port_window_size(PortNone, u32 w, u32 h);
u32 w2c_port_poll_event(PortNone, u32 ev); u32 w2c_port_key_state(PortNone, u32 vk); u32 w2c_port_pad_read(PortNone, u32 index, u32 out);
u32 w2c_port_audio_open(PortNone, u32 rate, u32 channels); void w2c_port_audio_write(PortNone, u32 pcm, u32 n);
u64 w2c_port_audio_played(PortNone); void w2c_port_audio_close(PortNone);
u32 w2c_port_vr_on(PortNone); u32 w2c_port_vr_scene(PortNone, u32 f, u32 s); void w2c_port_vr_mask(PortNone, u32 mask, u32 stride, u32 shown3d, u32 clear); void w2c_port_vr_text(PortNone, u32 which, u32 at, u32 stride, const i32 rect[4]);
void vr_mario(const float feet[3]); int vr_first(void);       /* vr.c: goes with the next picture; 1: seen out of Mario's eyes */
void vr_none(void);                                      /* vr.c: the picture that comes now is no level's */
#endif
