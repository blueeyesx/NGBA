/* NGBA: simbol gpSP yang di libretro berasal dari frontend (kabel link, netplay, input savestate). */
#include "common.h"
u32 netplay_num_clients = 0, netplay_client_id = 0;
void netpacket_poll_receive(void) {}
void netpacket_send(uint16_t client_id, const void* buf, size_t len) { (void) client_id; (void) buf; (void) len; }
bool input_check_savestate(const u8* src) { (void) src; return true; }
bool input_read_savestate(const u8* src) { (void) src; return true; }
unsigned input_write_savestate(u8* dst) { (void) dst; return 0; }
volatile unsigned int ngba_stub_unused;
unsigned int jit_native_count = 0;   /* dipakai baris log di ui_engine.cpp */
float audio_samples_accumulator = 0.0f;

/* di libretro didefinisikan oleh libretro.c */
u32 skip_next_frame = 0;
int dynarec_enable = 0;
int sprite_limit = 1;
boot_mode selected_boot_mode = boot_game;
u32 idle_loop_target_pc = 0xFFFFFFFF;
u32 translation_gate_targets = 0;
u32 translation_gate_target_pc[MAX_TRANSLATION_GATES];
