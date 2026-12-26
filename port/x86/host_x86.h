/* port/x86/host_x86.h -- the phone (android/native/host.c, picture.c) for win_ui.c and draw_game.c */
#ifndef HOST_X86_H
#define HOST_X86_H
struct w2c_port;
int host_on(void);                                       /* a screen shows this run; 0: X86_SIZE */
void host_start(void);
int host_open(u32 *w, u32 *h);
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
void host_rest(void);                                    /* waits while the app is in the background, unless host_stay */
void host_show(u32 src, u32 w, u32 h, i32 stride, const i32 dst[4]);
int host_take(void *to, int w, int h);                  /* the next picture shown, B8G8R8A8 from the top down; 0: none came */
/* port_host.h's imports, as android/native/picture.c has them: addresses in the program's memory */
typedef struct w2c_port *PortNone;
u32 w2c_port_present(PortNone, u32 src, u32 sw, u32 sh, u32 stride, u32 dx, u32 dy, u32 dw, u32 dh);
u32 w2c_port_gpu_ready(PortNone); u32 w2c_port_gpu_card_ok(PortNone); u32 w2c_port_gpu_draw(PortNone, u32 f); void w2c_port_gpu_read(PortNone, u32 fb, u32 cover);
u32 w2c_port_gpu_present(PortNone, u32 card); u32 w2c_port_gpu_settle(PortNone, u32 s); u32 w2c_port_gpu_compose(PortNone, u32 c); u32 w2c_port_gpu_show(PortNone, u32 s);
#endif
