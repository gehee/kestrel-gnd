/* MY NATIVE MOD: the template game, as a program. A ring comes up ahead; through it is a point.
 * A game like templates/ar-game/main.luau, with rings that run out and a best. */
#define FPVOS_MOD_IMPLEMENTATION
#include "fpvos_mod.h"

static int score;
static fm_thing ring;

static void next_ring(void) {
    /* The goggles choose the place: 40 to 80 m ahead, clear of the ground and of the pilot. */
    ring = fm_add("ring", "place={ahead={40,80}}, life=%d", 30);
}

static void start(void) {   /* the quad took off, or the run starts over */
    score = 0;
    next_ring();
}

static void pass(void) {   /* it flew through the ring */
    score++;
    fm_flash(1, "+1");
    fm_sound("pass");
    next_ring();
}

static void expire(void) {   /* the ring's time ran out */
    fm_flash(0, "TOO LATE");
    fm_sound("miss");
    next_ring();
}

static void show(void) {   /* each picture: what the pilot reads */
    fm_title("SCORE %d", score);
    fm_sub("RING %.0f M", fm_get_num(ring, "dist"));   /* thing.dist */
    fm_call("hud.bar", "@%d", ring);   /* the ring's time left */
}

static void land(void) {
    if (fm_best_submit(score)) fm_sub("A NEW BEST");
    fm_title("%d %s", score, score == 1 ? "POINT" : "POINTS");
}

int main(void) {
    fm_on("start", start);
    fm_on("pass", pass);
    fm_on("expire", expire);
    fm_on("show", show);
    fm_on("land", land);
    return fm_run();
}
