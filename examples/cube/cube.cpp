// Draw a lit, vertex-coloured cube with ps2gl and no ps2glut.
// The D-pad changes the rotation speed about the X and Y axes.

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <kernel.h>
#include <libpad.h>
#include <loadfile.h>
#include <sifrpc.h>

#include "GL/gl.h"
#include "GL/ps2gl.h"
#include "ps2s/gs.h"

static char pad_buf[256] __attribute__((aligned(64)));

// Load the pad modules from ROM and open port 0, slot 0.
static int pad_init(void)
{
    SifInitRpc(0);
    if (SifLoadModule("rom0:SIO2MAN", 0, NULL) < 0)
        return 0;
    if (SifLoadModule("rom0:PADMAN", 0, NULL) < 0)
        return 0;
    padInit(0);
    return padPortOpen(0, 0, pad_buf);
}

// Return the buttons that are pressed now. A set bit is a pressed button.
static unsigned int pad_read(void)
{
    struct padButtonStatus status;
    int state = padGetState(0, 0);

    if (state != PAD_STATE_STABLE && state != PAD_STATE_FINDCTP1)
        return 0;
    if (padRead(0, 0, &status) == 0)
        return 0;
    return 0xffff ^ status.btns;
}

// Set the GS frame and depth buffers. Two 640x224 field buffers and one
// depth buffer use GS pages 0..209.
static void init_gs_memory(void)
{
    pgl_slot_handle_t frame_slot_0 = pglAddGsMemSlot(0, 70, GS::kPsm32);
    pgl_slot_handle_t frame_slot_1 = pglAddGsMemSlot(70, 70, GS::kPsm32);
    pgl_slot_handle_t depth_slot = pglAddGsMemSlot(140, 70, GS::kPsmz24);
    pglLockGsMemSlot(frame_slot_0);
    pglLockGsMemSlot(frame_slot_1);
    pglLockGsMemSlot(depth_slot);

    pgl_area_handle_t frame_area_0 = pglCreateGsMemArea(640, 224, GS::kPsm24);
    pgl_area_handle_t frame_area_1 = pglCreateGsMemArea(640, 224, GS::kPsm24);
    pgl_area_handle_t depth_area = pglCreateGsMemArea(640, 224, GS::kPsmz24);
    pglBindGsMemAreaToSlot(frame_area_0, frame_slot_0);
    pglBindGsMemAreaToSlot(frame_area_1, frame_slot_1);
    pglBindGsMemAreaToSlot(depth_area, depth_slot);

    pglSetDrawBuffers(PGL_INTERLACED, frame_area_0, frame_area_1, depth_area);
    pglSetDisplayBuffers(PGL_INTERLACED, frame_area_0, frame_area_1);
}

static void init_gl(void)
{
    static const GLfloat ambient[] = { 0.25f, 0.25f, 0.25f, 1.0f };
    static const GLfloat diffuse[] = { 1.0f, 1.0f, 1.0f, 1.0f };
    static const GLfloat black[] = { 0.0f, 0.0f, 0.0f, 1.0f };

    glClearColor(0.1f, 0.1f, 0.15f, 0.0f);
    glEnable(GL_DEPTH_TEST);

    glEnable(GL_LIGHTING);
    glEnable(GL_LIGHT0);
    glLightfv(GL_LIGHT0, GL_AMBIENT, ambient);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, diffuse);
    glLightfv(GL_LIGHT0, GL_SPECULAR, black);

    // Use the vertex colour as the diffuse material colour. ps2gl can change
    // only GL_DIFFUSE for each vertex, so set the ambient material here.
    static const GLfloat material_ambient[] = { 0.5f, 0.5f, 0.5f, 1.0f };
    glMaterialfv(GL_FRONT, GL_AMBIENT, material_ambient);
    glEnable(GL_COLOR_MATERIAL);
    glColorMaterial(GL_FRONT, GL_DIFFUSE);

    glViewport(0, 0, 640, 448);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    float near_clip = 1.0f;
    float h = near_clip * tanf(40.0f * 3.14159265f / 360.0f);
    float w = h * 640.0f / 448.0f;
    glFrustum(-w, w, -h, h, near_clip, 100.0f);
    glMatrixMode(GL_MODELVIEW);
}

// Each face has a normal and one colour for each of its four corners.
struct face {
    GLfloat normal[3];
    int corner[4];
    GLfloat color[4][3];
};

static void draw_cube(void)
{
    static const GLfloat points[8][3] = {
        { -1, 1, -1 }, { -1, 1, 1 }, { 1, 1, 1 }, { 1, 1, -1 },
        { -1, -1, -1 }, { -1, -1, 1 }, { 1, -1, 1 }, { 1, -1, -1 }
    };
    static const struct face faces[6] = {
        { { 0, 1, 0 }, { 0, 1, 2, 3 },
            { { 1, 0, 0 }, { 1, 1, 0 }, { 1, 1, 1 }, { 1, 0, 1 } } },
        { { 0, -1, 0 }, { 7, 6, 5, 4 },
            { { 0, 1, 0 }, { 0, 1, 1 }, { 0, 0, 1 }, { 0, 0, 0 } } },
        { { -1, 0, 0 }, { 0, 4, 5, 1 },
            { { 1, 0, 0 }, { 0, 0, 0 }, { 0, 0, 1 }, { 1, 1, 0 } } },
        { { 1, 0, 0 }, { 2, 6, 7, 3 },
            { { 1, 1, 1 }, { 0, 1, 1 }, { 0, 1, 0 }, { 1, 0, 1 } } },
        { { 0, 0, 1 }, { 1, 5, 6, 2 },
            { { 1, 1, 0 }, { 0, 0, 1 }, { 0, 1, 1 }, { 1, 1, 1 } } },
        { { 0, 0, -1 }, { 3, 7, 4, 0 },
            { { 1, 0, 1 }, { 0, 1, 0 }, { 0, 0, 0 }, { 1, 0, 0 } } },
    };

    glBegin(GL_QUADS);
    for (int f = 0; f < 6; f++) {
        glNormal3fv(faces[f].normal);
        for (int v = 0; v < 4; v++) {
            glColor3fv(faces[f].color[v]);
            glVertex3fv(points[faces[f].corner[v]]);
        }
    }
    glEnd();
}

int main(int argc, char** argv)
{
    (void)argc;
    (void)argv;

    if (!pad_init())
        printf("cube: pad is not available\n");

    // Reset the GIF. OSDSYS can leave PATH3 busy, and then the GIF ignores
    // PATH1 and PATH2 transfers.
    *GIF::Registers::ctrl = 1;
    SetGsCrt(1, 2, 1);

    pglInit(64 * 1024, 1000);
    init_gs_memory();
    init_gl();

    static const GLfloat light_dir[] = { -1.0f, 1.0f, 1.0f, 0.0f };
    float angle_x = 0.0f, angle_y = 0.0f;
    float speed_x = 0.5f, speed_y = 1.0f;
    unsigned int old_buttons = 0;
    int first_frame = 1;

    for (;;) {
        unsigned int buttons = pad_read();
        unsigned int pushed = buttons & ~old_buttons;
        old_buttons = buttons;

        if (pushed & PAD_UP)
            speed_x -= 0.5f;
        if (pushed & PAD_DOWN)
            speed_x += 0.5f;
        if (pushed & PAD_LEFT)
            speed_y -= 0.5f;
        if (pushed & PAD_RIGHT)
            speed_y += 0.5f;
        angle_x = fmodf(angle_x + speed_x, 360.0f);
        angle_y = fmodf(angle_y + speed_y, 360.0f);

        pglBeginGeometry();
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glLoadIdentity();
        glLightfv(GL_LIGHT0, GL_POSITION, light_dir);
        glTranslatef(0.0f, 0.0f, -6.0f);
        glRotatef(angle_x, 1.0f, 0.0f, 0.0f);
        glRotatef(angle_y, 0.0f, 1.0f, 0.0f);
        draw_cube();
        pglEndGeometry();

        // Wait for VU1 to finish the previous frame. There is no previous
        // frame on the first pass.
        if (!first_frame)
            pglFinishRenderingGeometry(PGL_DONT_FORCE_IMMEDIATE_STOP);
        first_frame = 0;

        pglWaitForVSync();
        pglSwapBuffers();
        pglRenderGeometry();
    }

    return 0;
}
