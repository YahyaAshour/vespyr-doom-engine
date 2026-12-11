#ifndef DOOM_PROOF_H
#define DOOM_PROOF_H
/* Android build: the badge's Proof A hooks (d_main.c, g_game.c), stubbed in i_main.c. */
void proof_timedemo_done(unsigned gametics, unsigned realtics); /* a timedemo ended: report it and end the engine */
void proof_demo_advanced(int demosequence);                    /* nothing on the phone */
#endif
