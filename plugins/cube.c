/*
 * Copyright © 2005 Novell, Inc.
 *
 * Permission to use, copy, modify, distribute, and sell this software
 * and its documentation for any purpose is hereby granted without
 * fee, provided that the above copyright notice appear in all copies
 * and that both that copyright notice and this permission notice
 * appear in supporting documentation, and that the name of
 * Novell, Inc. not be used in advertising or publicity pertaining to
 * distribution of the software without specific, written prior permission.
 * Novell, Inc. makes no representations about the suitability of this
 * software for any purpose. It is provided "as is" without express or
 * implied warranty.
 *
 * NOVELL, INC. DISCLAIMS ALL WARRANTIES WITH REGARD TO THIS SOFTWARE,
 * INCLUDING ALL IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS, IN
 * NO EVENT SHALL NOVELL, INC. BE LIABLE FOR ANY SPECIAL, INDIRECT OR
 * CONSEQUENTIAL DAMAGES OR ANY DAMAGES WHATSOEVER RESULTING FROM LOSS
 * OF USE, DATA OR PROFITS, WHETHER IN AN ACTION OF CONTRACT,
 * NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF OR IN CONNECTION
 * WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 *
 * Author: David Reveman <davidr@novell.com>
 *         Mirco Müller <macslow@bangang.de> (Skydome support)
 */

#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdio.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <signal.h>
#include <unistd.h>

#include <X11/Xatom.h>
#include <X11/Xproto.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>

#include <compiz-cube.h>

static CompMetadata cubeMetadata;

static int cubeCorePrivateIndex;
static int cubeDisplayPrivateIndex;

static void cubePaintKernel (CompScreen              *s,
			     const ScreenPaintAttrib *sAttrib,
			     const CompTransform     *transform,
			     CompOutput              *output);

#define NUM_OPTIONS(s) (sizeof ((s)->opt) / sizeof (CompOption))

static void
cubeLoadImg (CompScreen *s,
	     int	n)
{
    unsigned int    width, height;
    int		    pw, ph;
    CompOptionValue *imgFiles;
    int		    imgNFile;

    CUBE_SCREEN (s);

    imgFiles = cs->opt[CUBE_SCREEN_OPTION_IMAGES].value.list.value;
    imgNFile = cs->opt[CUBE_SCREEN_OPTION_IMAGES].value.list.nValue;

    if (!cs->fullscreenOutput)
    {
	pw = s->width;
	ph = s->height;
    }
    else
    {
	pw = s->outputDev[0].width;
	ph = s->outputDev[0].height;
    }

    if (!imgNFile || cs->pw != pw || cs->ph != ph)
    {
	finiTexture (s, &cs->texture);
	initTexture (s, &cs->texture);

	if (!imgNFile)
	    return;
    }

    cs->imgCurFile = n % imgNFile;

    if (!readImageToTexture (s, &cs->texture,
			    imgFiles[cs->imgCurFile].s,
			    &width, &height))
    {
	compLogMessage ("cube", CompLogLevelWarn,
			"Failed to load slide: %s",
			imgFiles[cs->imgCurFile].s);

	finiTexture (s, &cs->texture);
	initTexture (s, &cs->texture);

	return;
    }

    cs->tc[0] = COMP_TEX_COORD_X (&cs->texture.matrix, width / 2.0f);
    cs->tc[1] = COMP_TEX_COORD_Y (&cs->texture.matrix, height / 2.0f);

    if (cs->opt[CUBE_SCREEN_OPTION_SCALE_IMAGE].value.b)
    {
	cs->tc[2] = COMP_TEX_COORD_X (&cs->texture.matrix, width);
	cs->tc[3] = COMP_TEX_COORD_Y (&cs->texture.matrix, 0.0f);

	cs->tc[4] = COMP_TEX_COORD_X (&cs->texture.matrix, 0.0f);
	cs->tc[5] = COMP_TEX_COORD_Y (&cs->texture.matrix, 0.0f);

	cs->tc[6] = COMP_TEX_COORD_X (&cs->texture.matrix, 0.0f);
	cs->tc[7] = COMP_TEX_COORD_Y (&cs->texture.matrix, height);

	cs->tc[8] = COMP_TEX_COORD_X (&cs->texture.matrix, width);
	cs->tc[9] = COMP_TEX_COORD_Y (&cs->texture.matrix, height);

	cs->tc[10] = COMP_TEX_COORD_X (&cs->texture.matrix, width);
	cs->tc[11] = COMP_TEX_COORD_Y (&cs->texture.matrix, 0.0f);
    }
    else
    {
	float x1 = width  / 2.0f - pw / 2.0f;
	float y1 = height / 2.0f - ph / 2.0f;
	float x2 = width  / 2.0f + pw / 2.0f;
	float y2 = height / 2.0f + ph / 2.0f;

	cs->tc[2] = COMP_TEX_COORD_X (&cs->texture.matrix, x2);
	cs->tc[3] = COMP_TEX_COORD_Y (&cs->texture.matrix, y1);

	cs->tc[4] = COMP_TEX_COORD_X (&cs->texture.matrix, x1);
	cs->tc[5] = COMP_TEX_COORD_Y (&cs->texture.matrix, y1);

	cs->tc[6] = COMP_TEX_COORD_X (&cs->texture.matrix, x1);
	cs->tc[7] = COMP_TEX_COORD_Y (&cs->texture.matrix, y2);

	cs->tc[8] = COMP_TEX_COORD_X (&cs->texture.matrix, x2);
	cs->tc[9] = COMP_TEX_COORD_Y (&cs->texture.matrix, y2);

	cs->tc[10] = COMP_TEX_COORD_X (&cs->texture.matrix, x2);
	cs->tc[11] = COMP_TEX_COORD_Y (&cs->texture.matrix, y1);
    }
}

static Bool
cubeUpdateGeometry (CompScreen *s,
		    int	       sides,
		    Bool       invert)
{
    GLfloat radius, distance;
    GLfloat *v;
    int     i, n;

    CUBE_SCREEN (s);

    sides *= cs->nOutput;

    distance = 0.5f / tanf (M_PI / sides);
    radius   = 0.5f / sinf (M_PI / sides);

    n = (sides + 2) * 2;

    if (cs->nVertices != n)
    {
	v = realloc (cs->vertices, sizeof (GLfloat) * n * 3);
	if (!v)
	    return FALSE;

	cs->nVertices = n;
	cs->vertices  = v;
    }
    else
	v = cs->vertices;

    *v++ = 0.0f;
    *v++ = 0.5 * invert;
    *v++ = 0.0f;

    for (i = 0; i <= sides; i++)
    {
	*v++ = radius * sinf (i * 2 * M_PI / sides + M_PI / sides);
	*v++ = 0.5 * invert;
	*v++ = radius * cosf (i * 2 * M_PI / sides + M_PI / sides);
    }

    *v++ = 0.0f;
    *v++ = -0.5 * invert;
    *v++ = 0.0f;

    for (i = sides; i >= 0; i--)
    {
	*v++ = radius * sinf (i * 2 * M_PI / sides + M_PI / sides);
	*v++ = -0.5 * invert;
	*v++ = radius * cosf (i * 2 * M_PI / sides + M_PI / sides);
    }

    cs->invert	 = invert;
    cs->distance = distance;

    return TRUE;
}

static void
cubeUpdateOutputs (CompScreen *s)
{
    BoxPtr pBox0, pBox1;
    int    i, j, k, x;

    CUBE_SCREEN (s);

    k = 0;

    cs->fullscreenOutput = TRUE;

    for (i = 0; i < s->nOutputDev; i++)
    {
	cs->outputMask[i] = -1;

	/* dimensions must match first output */
	if (s->outputDev[i].width  != s->outputDev[0].width ||
	    s->outputDev[i].height != s->outputDev[0].height)
	    continue;

	pBox0 = &s->outputDev[0].region.extents;
	pBox1 = &s->outputDev[i].region.extents;

	/* top and bottom line must match first output */
	if (pBox0->y1 != pBox1->y1 || pBox0->y2 != pBox1->y2)
	    continue;

	k++;

	for (j = 0; j < s->nOutputDev; j++)
	{
	    pBox0 = &s->outputDev[j].region.extents;

	    /* must not intersect other output region */
	    if (i != j && pBox0->x2 > pBox1->x1 && pBox0->x1 < pBox1->x2)
	    {
		k--;
		break;
	    }
	}
    }

    if (cs->moMode == CUBE_MOMODE_ONE)
    {
	cs->fullscreenOutput = FALSE;
	cs->nOutput = 1;
	return;
    }

    if (cs->moMode == CUBE_MOMODE_MULTI)
    {
	cs->fullscreenOutput = TRUE;
	cs->nOutput = 1;
	return;
    }

    if (k != s->nOutputDev)
    {
	cs->fullscreenOutput = FALSE;
	cs->nOutput = 1;
	return;
    }

    /* add output indices from left to right */
    j = 0;
    for (;;)
    {
	x = MAXSHORT;
	k = -1;

	for (i = 0; i < s->nOutputDev; i++)
	{
	    if (cs->outputMask[i] != -1)
		continue;

	    if (s->outputDev[i].region.extents.x1 < x)
	    {
		x = s->outputDev[i].region.extents.x1;
		k = i;
	    }
	}

	if (k < 0)
	    break;

	cs->outputMask[k] = j;
	cs->output[j]     = k;

	j++;
    }

    cs->nOutput = j;

    if (cs->nOutput == 1)
    {
	if (s->outputDev[0].width  != s->width ||
	    s->outputDev[0].height != s->height)
	    cs->fullscreenOutput = FALSE;
    }
}

static CompOption *
cubeGetScreenOptions (CompPlugin *plugin,
		      CompScreen *screen,
		      int	 *count)
{
    CUBE_SCREEN (screen);

    *count = NUM_OPTIONS (cs);
    return cs->opt;
}

static void
cubeUpdateSkyDomeTexture (CompScreen *screen)
{
    CUBE_SCREEN (screen);

    finiTexture (screen, &cs->sky);
    initTexture (screen, &cs->sky);

    if (!cs->opt[CUBE_SCREEN_OPTION_SKYDOME].value.b)
	return;

    if (strlen (cs->opt[CUBE_SCREEN_OPTION_SKYDOME_IMG].value.s) == 0 ||
	!readImageToTexture (screen,
			     &cs->sky,
			     cs->opt[CUBE_SCREEN_OPTION_SKYDOME_IMG].value.s,
			     &cs->skyW,
			     &cs->skyH))
    {
	GLfloat aaafTextureData[128][128][3];
	GLfloat fRStart = (GLfloat)
	    cs->opt[CUBE_SCREEN_OPTION_SKYDOME_GRAD_START].value.c[0] / 0xffff;
	GLfloat fGStart = (GLfloat)
	    cs->opt[CUBE_SCREEN_OPTION_SKYDOME_GRAD_START].value.c[1] / 0xffff;
	GLfloat fBStart = (GLfloat)
	    cs->opt[CUBE_SCREEN_OPTION_SKYDOME_GRAD_START].value.c[2] / 0xffff;
	GLfloat fREnd = (GLfloat)
	    cs->opt[CUBE_SCREEN_OPTION_SKYDOME_GRAD_END].value.c[0] / 0xffff;
	GLfloat fGEnd = (GLfloat)
	    cs->opt[CUBE_SCREEN_OPTION_SKYDOME_GRAD_END].value.c[1] / 0xffff;
	GLfloat fBEnd = (GLfloat)
	    cs->opt[CUBE_SCREEN_OPTION_SKYDOME_GRAD_END].value.c[2] / 0xffff;
	GLfloat fRStep = (fREnd - fRStart) / 128.0f;
	GLfloat fGStep = (fGEnd - fGStart) / 128.0f;
	GLfloat fBStep = (fBStart - fBEnd) / 128.0f;
	GLfloat fR = fRStart;
	GLfloat fG = fGStart;
	GLfloat fB = fBStart;

	int	iX, iY;

	for (iX = 127; iX >= 0; iX--)
	{
	    fR += fRStep;
	    fG += fGStep;
	    fB -= fBStep;

	    for (iY = 0; iY < 128; iY++)
	    {
		aaafTextureData[iX][iY][0] = fR;
		aaafTextureData[iX][iY][1] = fG;
		aaafTextureData[iX][iY][2] = fB;
	    }
	}

	cs->sky.target = GL_TEXTURE_2D;
	cs->sky.filter = GL_LINEAR;
	cs->sky.wrap   = GL_CLAMP_TO_EDGE;

	cs->sky.matrix.xx = 1.0 / 128.0;
	cs->sky.matrix.yy = -1.0 / 128.0;
	cs->sky.matrix.xy = 0;
	cs->sky.matrix.yx = 0;
	cs->sky.matrix.x0 = 0;
	cs->sky.matrix.y0 = 1.0;

	cs->skyW = 128;
	cs->skyH = 128;

	glGenTextures (1, &cs->sky.name);
	glBindTexture (cs->sky.target, cs->sky.name);

	glTexParameteri (cs->sky.target, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri (cs->sky.target, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

	glTexParameteri (cs->sky.target, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri (cs->sky.target, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

	glTexImage2D (cs->sky.target,
		      0,
		      GL_RGB,
		      128,
		      128,
		      0,
		      GL_RGB,
		      GL_FLOAT,
		      aaafTextureData);

	glBindTexture (cs->sky.target, 0);
    }
}

static Bool
fillCircleTable (GLfloat   **ppSint,
		 GLfloat   **ppCost,
		 const int n)
{
    const GLfloat angle = 2 * M_PI / (GLfloat) ((n == 0) ? 1 : n);
    const int	  size = abs (n);
    int		  i;

    *ppSint = (GLfloat *) calloc (sizeof (GLfloat), size + 1);
    *ppCost = (GLfloat *) calloc (sizeof (GLfloat), size + 1);

    if (!(*ppSint) || !(*ppCost))
    {
	free (*ppSint);
	free (*ppCost);

	return FALSE;
    }

    (*ppSint)[0] = 0.0;
    (*ppCost)[0] = 1.0;

    for (i = 1; i < size; i++)
    {
	(*ppSint)[i] = sin (angle * i);
	(*ppCost)[i] = cos (angle * i);
    }

    (*ppSint)[size] = (*ppSint)[0];
    (*ppCost)[size] = (*ppCost)[0];

    return TRUE;
}

static void
cubeUpdateSkyDomeList (CompScreen *s,
		       GLfloat	  fRadius)
{
    GLint   iSlices = 128;
    GLint   iStacks = 64;
    GLfloat afTexCoordX[4];
    GLfloat afTexCoordY[4];
    GLfloat *sint1;
    GLfloat *cost1;
    GLfloat *sint2;
    GLfloat *cost2;
    GLfloat r;
    GLfloat x;
    GLfloat y;
    GLfloat z;
    int	    i;
    int	    j;
    int	    iStacksStart;
    int	    iStacksEnd;
    int	    iSlicesStart;
    int	    iSlicesEnd;
    GLfloat fStepX;
    GLfloat fStepY;

    CUBE_SCREEN (s);

    if (cs->opt[CUBE_SCREEN_OPTION_SKYDOME_ANIM].value.b)
    {
	iStacksStart = 11; /* min.   0 */
	iStacksEnd = 53;   /* max.  64 */
	iSlicesStart = 0;  /* min.   0 */
	iSlicesEnd = 128;  /* max. 128 */
    }
    else
    {
	iStacksStart = 21; /* min.   0 */
	iStacksEnd = 43;   /* max.  64 */
	iSlicesStart = 21; /* min.   0 */
	iSlicesEnd = 44;   /* max. 128 */
    }

    fStepX = 1.0 / (GLfloat) (iSlicesEnd - iSlicesStart);
    fStepY = 1.0 / (GLfloat) (iStacksEnd - iStacksStart);

    if (!fillCircleTable (&sint1, &cost1, -iSlices))
	return;

    if (!fillCircleTable (&sint2, &cost2, iStacks * 2))
    {
	free (sint1);
	free (cost1);
	return;
    }

    afTexCoordX[0] = 1.0f;
    afTexCoordY[0] = 1.0f - fStepY;
    afTexCoordX[1] = 1.0f - fStepX;
    afTexCoordY[1] = 1.0f - fStepY;
    afTexCoordX[2] = 1.0f - fStepX;
    afTexCoordY[2] = 1.0f;
    afTexCoordX[3] = 1.0f;
    afTexCoordY[3] = 1.0f;

    if (!cs->skyListId)
	cs->skyListId = glGenLists (1);

    glNewList (cs->skyListId, GL_COMPILE);

    enableTexture (s, &cs->sky, COMP_TEXTURE_FILTER_GOOD);

    glBegin (GL_QUADS);

    for (i = iStacksStart; i < iStacksEnd; i++)
    {
	afTexCoordX[0] = 1.0f;
	afTexCoordX[1] = 1.0f - fStepX;
	afTexCoordX[2] = 1.0f - fStepX;
	afTexCoordX[3] = 1.0f;

	for (j = iSlicesStart; j < iSlicesEnd; j++)
	{
	    /* bottom-right */
	    z = cost2[i];
	    r = sint2[i];
	    x = cost1[j];
	    y = sint1[j];

	    glTexCoord2f (
		COMP_TEX_COORD_X (&cs->sky.matrix, afTexCoordX[3] * cs->skyW),
		COMP_TEX_COORD_Y (&cs->sky.matrix, afTexCoordY[3] * cs->skyH));
	    glVertex3f (x * r * fRadius, y * r * fRadius, z * fRadius);

	    /* top-right */
	    z = cost2[i + 1];
	    r = sint2[i + 1];
	    x = cost1[j];
	    y = sint1[j];

	    glTexCoord2f (
		COMP_TEX_COORD_X (&cs->sky.matrix, afTexCoordX[0] * cs->skyW),
		COMP_TEX_COORD_Y (&cs->sky.matrix, afTexCoordY[0] * cs->skyH));
	    glVertex3f (x * r * fRadius, y * r * fRadius, z * fRadius);

	    /* top-left */
	    z = cost2[i + 1];
	    r = sint2[i + 1];
	    x = cost1[j + 1];
	    y = sint1[j + 1];

	    glTexCoord2f (
		COMP_TEX_COORD_X (&cs->sky.matrix, afTexCoordX[1] * cs->skyW),
		COMP_TEX_COORD_Y (&cs->sky.matrix, afTexCoordY[1] * cs->skyH));
	    glVertex3f (x * r * fRadius, y * r * fRadius, z * fRadius);

	    /* bottom-left */
	    z = cost2[i];
	    r = sint2[i];
	    x = cost1[j + 1];
	    y = sint1[j + 1];

	    glTexCoord2f (
		COMP_TEX_COORD_X (&cs->sky.matrix, afTexCoordX[2] * cs->skyW),
		COMP_TEX_COORD_Y (&cs->sky.matrix, afTexCoordY[2] * cs->skyH));
	    glVertex3f (x * r * fRadius, y * r * fRadius, z * fRadius);

	    afTexCoordX[0] -= fStepX;
	    afTexCoordX[1] -= fStepX;
	    afTexCoordX[2] -= fStepX;
	    afTexCoordX[3] -= fStepX;
	}

	afTexCoordY[0] -= fStepY;
	afTexCoordY[1] -= fStepY;
	afTexCoordY[2] -= fStepY;
	afTexCoordY[3] -= fStepY;
    }

    glEnd ();

    disableTexture (s, &cs->sky);

    glEndList ();

    free (sint1);
    free (cost1);
    free (sint2);
    free (cost2);
}

static Bool
cubeSetScreenOption (CompPlugin      *plugin,
		     CompScreen      *screen,
		     const char	     *name,
		     CompOptionValue *value)
{
    CompOption *o;
    int	       index;

    CUBE_SCREEN (screen);

    o = compFindOption (cs->opt, NUM_OPTIONS (cs), name, &index);
    if (!o)
	return FALSE;

    switch (index) {
    case CUBE_SCREEN_OPTION_COLOR:
	if (compSetColorOption (o, value))
	{
	    memcpy (cs->color, o->value.c, sizeof (cs->color));
	    damageScreen (screen);
	    return TRUE;
	}
	break;
    case CUBE_SCREEN_OPTION_IN:
	if (compSetBoolOption (o, value))
	{
	    if (cubeUpdateGeometry (screen, screen->hsize, o->value.b ? -1 : 1))
		return TRUE;
	}
	break;
    case CUBE_SCREEN_OPTION_SCALE_IMAGE:
	if (compSetBoolOption (o, value))
	{
	    cubeLoadImg (screen, cs->imgCurFile);
	    damageScreen (screen);

	    return TRUE;
	}
	break;
    case CUBE_SCREEN_OPTION_IMAGES:
	if (compSetOptionList (o, value))
	{
	    cubeLoadImg (screen, cs->imgCurFile);
	    damageScreen (screen);

	    return TRUE;
	}
	break;
    case CUBE_SCREEN_OPTION_SKYDOME:
	if (compSetBoolOption (o, value))
	{
	    cubeUpdateSkyDomeTexture (screen);
	    cubeUpdateSkyDomeList (screen, 1.0f);
	    damageScreen (screen);
	    return TRUE;
	}
	break;
    case CUBE_SCREEN_OPTION_SKYDOME_IMG:
	if (compSetStringOption (o, value))
	{
	    cubeUpdateSkyDomeTexture (screen);
	    cubeUpdateSkyDomeList (screen, 1.0f);
	    damageScreen (screen);
	    return TRUE;
	}
	break;
    case CUBE_SCREEN_OPTION_SKYDOME_ANIM:
	if (compSetBoolOption (o, value))
	{
	    cubeUpdateSkyDomeTexture (screen);
	    cubeUpdateSkyDomeList (screen, 1.0f);
	    damageScreen (screen);
	    return TRUE;
	}
	break;
    case CUBE_SCREEN_OPTION_SKYDOME_GALAXY:
	if (compSetBoolOption (o, value))
	{
	    damageScreen (screen);
	    return TRUE;
	}
	break;
    case CUBE_SCREEN_OPTION_SKYDOME_GRAD_START:
	if (compSetColorOption (o, value))
	{
	    cubeUpdateSkyDomeTexture (screen);
	    cubeUpdateSkyDomeList (screen, 1.0f);
	    damageScreen (screen);
	    return TRUE;
	}
	break;
    case CUBE_SCREEN_OPTION_SKYDOME_GRAD_END:
	if (compSetColorOption (o, value))
	{
	    cubeUpdateSkyDomeTexture (screen);
	    cubeUpdateSkyDomeList (screen, 1.0f);
	    damageScreen (screen);
	    return TRUE;
	}
	break;
    case CUBE_SCREEN_OPTION_MULTIOUTPUT_MODE:
	if (compSetIntOption (o, value))
	{
	    cs->moMode = o->value.i;
	    cubeUpdateOutputs (screen);
	    cubeUpdateGeometry (screen, screen->hsize, cs->invert);
	    damageScreen (screen);
	    return TRUE;
	}
	break;
    default:
	return compSetScreenOption (screen, o, value);
    }

    return FALSE;
}

static int
adjustVelocity (CubeScreen *cs)
{
    float unfold, adjust, amount;

    if (cs->unfolded)
	unfold = 1.0f - cs->unfold;
    else
	unfold = 0.0f - cs->unfold;

    adjust = unfold * 0.02f * cs->opt[CUBE_SCREEN_OPTION_ACCELERATION].value.f;
    amount = fabs (unfold);
    if (amount < 1.0f)
	amount = 1.0f;
    else if (amount > 3.0f)
	amount = 3.0f;

    cs->unfoldVelocity = (amount * cs->unfoldVelocity + adjust) /
	(amount + 2.0f);

    return (fabs (unfold) < 0.002f && fabs (cs->unfoldVelocity) < 0.01f);
}

/* The usual mouse activation is owned by the rotate plugin.  In that
 * case cube->grabIndex is zero, but rotate holds the active screen grab. */
static Bool
cubeIsActive (CompScreen *s)
{
    int i;

    CUBE_SCREEN (s);

    if (cs->grabIndex)
	return TRUE;

    for (i = 0; i < s->maxGrab; i++)
	if (s->grabs[i].active &&
	    strcmp (s->grabs[i].name, "rotate") == 0)
	    return TRUE;

    return FALSE;
}

static void
cubeStopAudio (CubeScreen *cs)
{
    if (cs->audioFd >= 0)
	close (cs->audioFd);

    if (cs->audioPid > 0)
    {
	kill (cs->audioPid, SIGTERM);
	waitpid (cs->audioPid, NULL, 0);
    }

    cs->audioFd = -1;
    cs->audioPid = -1;
}

static void
cubeStartAudio (CubeScreen *cs)
{
    int pipefd[2];
    char sink[256];
    char device[280];
    FILE *defaultSink;
    pid_t pid;

    cs->audioPid = -1;
    cs->audioFd = -1;

    defaultSink = popen ("pactl get-default-sink", "r");
    if (!defaultSink || !fgets (sink, sizeof (sink), defaultSink))
    {
	if (defaultSink) pclose (defaultSink);
	return;
    }
    pclose (defaultSink);

    sink[strcspn (sink, "\\r\\n")] = '\0';
    if (!sink[0] || strpbrk (sink, "'\\\";|&`$"))
	return;

    snprintf (device, sizeof (device), "%s.monitor", sink);
    if (pipe (pipefd) < 0)
	return;

    pid = fork ();
    if (pid == 0)
    {
	close (pipefd[0]);
	dup2 (pipefd[1], STDOUT_FILENO);
	close (pipefd[1]);
	execlp ("parec", "parec", "--device", device,
		"--format=s16le", "--rate=8000", "--channels=1",
		"--latency-msec=30", (char *) NULL);
	_exit (127);
    }

    close (pipefd[1]);
    if (pid < 0)
    {
	close (pipefd[0]);
	return;
    }

    fcntl (pipefd[0], F_SETFL, O_NONBLOCK);
    cs->audioPid = pid;
    cs->audioFd = pipefd[0];
}

static void
cubeUpdateAudio (CubeScreen *cs)
{
    short samples[512];
    ssize_t bytes;
    int i, count;
    float level = 0.0f;
    float bass = 0.0f;
    float treble = 0.0f;
    float energy;
    float onset;
    float baseline;

    if (cs->audioFd < 0)
	return;

    bytes = read (cs->audioFd, samples, sizeof (samples));
    if (bytes <= 0)
	return;

    count = bytes / (int) sizeof (short);
    for (i = 0; i < count; i++)
    {
	float sample = fabsf ((float) samples[i] / 32768.0f);
	float difference;

	cs->audioLowpass += (sample - cs->audioLowpass) * 0.12f;
	difference = fabsf (sample - cs->audioPreviousSample);
	level += sample;
	bass += cs->audioLowpass;
	treble += difference;
	cs->audioPreviousSample = sample;
    }

    level /= count;
    bass /= count;
    treble /= count;

    /* Detect an onset against a slowly adapting noise floor.  This is more
     * useful for a visualizer than the smoothed volume alone: a beat is the
     * sudden rise, not just a permanently loud song. */
    energy = level * 0.65f + bass * 0.35f;
    baseline = cs->audioBeatAverage;
    if (baseline < 0.0001f)
	baseline = energy;

    onset = energy - baseline;
    cs->audioBeatAverage += (energy - cs->audioBeatAverage) *
	(energy > cs->audioBeatAverage ? 0.035f : 0.010f);

    if (cs->audioBeatCooldown <= 0.0f &&
	energy > 0.008f &&
	energy > baseline * 1.18f &&
	onset > MAX (0.003f, baseline * 0.20f))
    {
	float strength = 0.20f + onset * 12.0f;

	if (energy > baseline * 1.45f)
	    strength += 0.25f;

	cs->audioBeat = MAX (cs->audioBeat, MIN (1.0f, strength));
	cs->audioBeatCooldown = 0.12f;
    }

    /* Attack quickly on a beat, then decay smoothly when the sound drops. */
    cs->audioLevel = level > cs->audioLevel ?
	cs->audioLevel * 0.45f + level * 0.55f :
	cs->audioLevel * 0.78f + level * 0.22f;
    cs->audioBass = bass > cs->audioBass ?
	cs->audioBass * 0.40f + bass * 0.60f :
	cs->audioBass * 0.76f + bass * 0.24f;
    cs->audioTreble = treble > cs->audioTreble ?
	cs->audioTreble * 0.35f + treble * 0.65f :
	cs->audioTreble * 0.72f + treble * 0.28f;
}

static void
cubePreparePaintScreen (CompScreen *s,
			int	   msSinceLastPaint)
{
    int   opt;
    float x, progress;

    CUBE_SCREEN (s);

    cubeUpdateAudio (cs);

    if (cs->grabIndex)
    {
	int   steps;
	float amount, chunk;

	amount = msSinceLastPaint * 0.2f *
	    cs->opt[CUBE_SCREEN_OPTION_SPEED].value.f;
	steps  = amount / (0.5f * cs->opt[CUBE_SCREEN_OPTION_TIMESTEP].value.f);
	if (!steps) steps = 1;
	chunk  = amount / (float) steps;

	while (steps--)
	{
	    cs->unfold += cs->unfoldVelocity * chunk;
	    if (cs->unfold > 1.0f)
		cs->unfold = 1.0f;

	    if (adjustVelocity (cs))
	    {
		if (cs->unfold < 0.5f)
		{
		    if (cs->grabIndex)
		    {
			removeScreenGrab (s, cs->grabIndex, NULL);
			cs->grabIndex = 0;
		    }

		    cs->unfold = 0.0f;
		}
		break;
	    }
	}
    }

    if (!cubeIsActive (s))
	cs->zoomTarget = 0.0f;

    cs->kernelTime += msSinceLastPaint *
	(0.004f + MIN (1.0f, cs->audioLevel * 8.0f) * 0.006f);

    /* Keep the galaxy on its own slow, continuous clock.  kernelTime is
     * intentionally reset every few seconds for the animated kernel, so it
     * cannot be used for a slow rotation without a visible jump. */
    if (cubeIsActive (s))
	cs->galaxyTime += msSinceLastPaint * 0.0001f;

    if (cs->audioBeatCooldown > 0.0f)
	cs->audioBeatCooldown -= msSinceLastPaint * 0.001f;

    cs->audioBeat *= expf (-msSinceLastPaint * 0.006f);
    if (cs->audioBeat < 0.001f)
	cs->audioBeat = 0.0f;

    /* Redraw the animated kernel only while the cube is visible.  Keeping
     * this damage request active while the cube is folded causes Compiz to
     * repaint the whole screen continuously and can saturate one CPU core. */
    if (cubeIsActive (s))
	damageScreen (s);

    if (cs->kernelTime > 2.0f * M_PI)
	cs->kernelTime = fmodf (cs->kernelTime, 2.0f * M_PI);

    if (cs->galaxyTime > 2.0f * M_PI)
	cs->galaxyTime = fmodf (cs->galaxyTime, 2.0f * M_PI);

    if (fabs (cs->zoom - cs->zoomTarget) > 0.001f)
	cs->zoom += (cs->zoomTarget - cs->zoom) * 0.18f;
    else
	cs->zoom = cs->zoomTarget;

    memset (cs->cleared, 0, sizeof (Bool) * s->nOutputDev);
    memset (cs->capsPainted, 0, sizeof (Bool) * s->nOutputDev);

    /* Transparency handling */
    if (cs->rotationState == RotationManual ||
	(cs->rotationState == RotationChange &&
	 !cs->opt[CUBE_SCREEN_OPTION_TRANSPARENT_MANUAL_ONLY].value.b))
    {
	opt = cs->lastOpacityIndex = CUBE_SCREEN_OPTION_ACTIVE_OPACITY;
    }
    else if (cs->rotationState == RotationChange)
    {
	opt = cs->lastOpacityIndex = CUBE_SCREEN_OPTION_INACTIVE_OPACITY;
    }
    else
    {
	opt = CUBE_SCREEN_OPTION_INACTIVE_OPACITY;
    }

    cs->toOpacity = (cs->opt[opt].value.f / 100.0f) * OPAQUE;

    (*cs->getRotation) (s, &x, &x, &progress);

    if (cs->desktopOpacity != cs->toOpacity ||
	(progress > 0.0 && progress < 1.0))
    {
	cs->desktopOpacity =
	    (cs->opt[CUBE_SCREEN_OPTION_INACTIVE_OPACITY].value.f -
	    ((cs->opt[CUBE_SCREEN_OPTION_INACTIVE_OPACITY].value.f -
	    cs->opt[cs->lastOpacityIndex].value.f) * progress))
	    / 100.0f * OPAQUE;

    }

    cs->paintAllViewports = (cs->desktopOpacity != OPAQUE);

    UNWRAP (cs, s, preparePaintScreen);
    (*s->preparePaintScreen) (s, msSinceLastPaint);
    WRAP (cs, s, preparePaintScreen, cubePreparePaintScreen);
}

static void
cubePaintScreen (CompScreen   *s,
		 CompOutput   *outputs,
		 int          numOutputs,
		 unsigned int mask)
{
    float x, progress;

    CUBE_SCREEN (s);

    (*cs->getRotation) (s, &x, &x, &progress);

    UNWRAP (cs, s, paintScreen);
    if (cs->moMode == CUBE_MOMODE_ONE && s->nOutputDev &&
        (progress > 0.0f || cs->desktopOpacity != OPAQUE))
	(*s->paintScreen) (s, &s->fullscreenOutput, 1, mask);
    else
	(*s->paintScreen) (s, outputs, numOutputs, mask);
    WRAP (cs, s, paintScreen, cubePaintScreen);
}

static Bool
cubePaintOutput (CompScreen		 *s,
		 const ScreenPaintAttrib *sAttrib,
		 const CompTransform	*transform,
		 Region			 region,
		 CompOutput		 *output,
		 unsigned int		 mask)
{
    Bool status;

    CUBE_SCREEN (s);


    if (cs->grabIndex || cubeIsActive (s) ||
	fabs (cs->zoom - cs->zoomTarget) > 0.001f ||
	cs->desktopOpacity != OPAQUE)
    {
	mask &= ~PAINT_SCREEN_REGION_MASK;
	mask |= PAINT_SCREEN_TRANSFORMED_MASK;
    }

    cs->srcOutput = (output->id != ~0) ? output->id : 0;
    /* Always use BTF painting on non-transformed screen */
    cs->paintOrder = BTF;

    UNWRAP (cs, s, paintOutput);
    status = (*s->paintOutput) (s, sAttrib, transform, region, output, mask);
    WRAP (cs, s, paintOutput, cubePaintOutput);

    return status;
}

static void
cubeDonePaintScreen (CompScreen *s)
{
    CUBE_SCREEN (s);

    if (cs->grabIndex || cs->desktopOpacity != cs->toOpacity)
	damageScreen (s);

    UNWRAP (cs, s, donePaintScreen);
    (*s->donePaintScreen) (s);
    WRAP (cs, s, donePaintScreen, cubeDonePaintScreen);
}

static Bool
cubeCheckOrientation (CompScreen              *s,
		      const ScreenPaintAttrib *sAttrib,
		      const CompTransform     *transform,
		      CompOutput              *outputPtr,
		      CompVector              *points)
{
    CompTransform sTransform = *transform;
    CompTransform mvp, pm;
    CompVector    pntA, pntB, pntC;
    CompVector    vecA, vecB, ortho;
    Bool          rv = FALSE;

    CUBE_SCREEN (s);

    (*s->applyScreenTransform) (s, sAttrib, outputPtr, &sTransform);
    matrixTranslate (&sTransform, cs->outputXOffset, -cs->outputYOffset, 0.0f);
    matrixScale (&sTransform, cs->outputXScale, cs->outputYScale, 1.0f);

    memcpy (pm.m, s->projection, sizeof (pm.m));
    matrixMultiply (&mvp, &pm, &sTransform);

    matrixMultiplyVector (&pntA, &points[0], &mvp);

    if (pntA.w < 0.0f)
	rv = !rv;

    matrixVectorDiv (&pntA);

    matrixMultiplyVector (&pntB, &points[1], &mvp);

    if (pntB.w < 0.0f)
	rv = !rv;

    matrixVectorDiv (&pntB);
    matrixMultiplyVector (&pntC, &points[2], &mvp);
    matrixVectorDiv (&pntC);

    vecA.x = pntC.x - pntA.x;
    vecA.y = pntC.y - pntA.y;
    vecA.z = pntC.z - pntA.z;

    vecB.x = pntC.x - pntB.x;
    vecB.y = pntC.y - pntB.y;
    vecB.z = pntC.z - pntB.z;

    ortho.x = vecA.y * vecB.z - vecA.z * vecB.y;
    ortho.y = vecA.z * vecB.x - vecA.x * vecB.z;
    ortho.z = vecA.x * vecB.y - vecA.y * vecB.x;

    if (ortho.z > 0.0f)
	rv = !rv;

    return rv;
}

static Bool
cubeShouldPaintViewport (CompScreen              *s,
			 const ScreenPaintAttrib *sAttrib,
			 const CompTransform     *transform,
			 CompOutput              *outputPtr,
			 PaintOrder              order)
{
    Bool  ftb;
    float pointZ;

    CUBE_SCREEN (s);

    pointZ = cs->invert * cs->distance;
    CompVector vPoints[3] = { {.v = { -0.5, 0.0, pointZ, 1.0 } },
			      {.v = {  0.0, 0.5, pointZ, 1.0 } },
			      {.v = {  0.0, 0.0, pointZ, 1.0 } } };

    ftb = (*cs->checkOrientation) (s, sAttrib, transform, outputPtr, vPoints);

    return (order == FTB && ftb) || (order == BTF && !ftb);
}

static void
cubeMoveViewportAndPaint (CompScreen		  *s,
			  const ScreenPaintAttrib *sAttrib,
			  const CompTransform	  *transform,
			  CompOutput		  *outputPtr,
			  unsigned int		  mask,
			  PaintOrder              paintOrder,
			  int			  dx)
{
    int   output;

    CUBE_SCREEN (s);

    if (!(*cs->shouldPaintViewport) (s,
				     sAttrib,
				     transform,
				     outputPtr,
				     paintOrder))
	return;

    output = (outputPtr->id != ~0) ? outputPtr->id : 0;

    cs->paintOrder = paintOrder;

    if (cs->nOutput > 1)
    {
	int cubeOutput, dView;

	/* translate to cube output */
	cubeOutput = cs->outputMask[output];

	/* convert from window movement to viewport movement */
	dView = -dx;

	cubeOutput += dView;

	dView      = cubeOutput / cs->nOutput;
	cubeOutput = cubeOutput % cs->nOutput;

	if (cubeOutput < 0)
	{
	    cubeOutput += cs->nOutput;
	    dView--;
	}

	/* translate back to compiz output */
	output = cs->srcOutput = cs->output[cubeOutput];

	setWindowPaintOffset (s, -dView * s->width, 0);
	(*cs->paintViewport) (s, sAttrib, transform,
			      &s->outputDev[output].region,
			      &s->outputDev[output], mask);
	setWindowPaintOffset (s, 0, 0);
    }
    else
    {
	Region region;

	setWindowPaintOffset (s, dx * s->width, 0);

	if (cs->moMode == CUBE_MOMODE_MULTI)
	    region = &outputPtr->region;
	else
	    region = &s->region;

	(*cs->paintViewport) (s, sAttrib, transform, region, outputPtr, mask);

	setWindowPaintOffset (s, 0, 0);
    }
}

static void
cubePaintAllViewports (CompScreen          *s,
		       ScreenPaintAttrib   *sAttrib,
		       const CompTransform *transform,
		       Region              region,
		       CompOutput          *outputPtr,
		       unsigned int        mask,
		       int                 xMove,
		       float               size,
		       int                 hsize,
		       PaintOrder          paintOrder)
{
    ScreenPaintAttrib sa = *sAttrib;

    int i;
    int xMoveAdd;
    int origXMoveAdd = 0; /* dx for the viewport we start
			     painting with (back-most). */
    int iFirstSign;       /* 1 if we do xMove += i first and
			     -1 if we do xMove -= i first. */

    CUBE_SCREEN (s);

    if (cs->invert == 1)
    {
	/* xMove ==> dx for the viewport which is the
	   nearest to the viewer in z axis.
	   xMove +/- hsize / 2 ==> dx for the viewport
	   which is the farthest to the viewer in z axis. */

	if ((sa.xRotate < 0.0f && hsize % 2 == 1) ||
	    (sa.xRotate > 0.0f && hsize % 2 == 0))
	{
	    origXMoveAdd = hsize / 2;
	    iFirstSign = 1;
	}
	else
	{
	    origXMoveAdd = -hsize / 2;
	    iFirstSign = -1;
	}
    }
    else
    {
	/* xMove is already the dx for farthest viewport. */
	if (sa.xRotate > 0.0f)
	    iFirstSign = -1;
	else
	    iFirstSign = 1;
    }

    for (i = 0; i <= hsize / 2; i++)
    {
	/* move to the correct viewport (back to front). */
	xMoveAdd = origXMoveAdd;	/* move to farthest viewport. */
	xMoveAdd += iFirstSign * i;	/* move i more viewports to
					   the right / left. */

	/* Needed especially for unfold.
	   We paint the viewports around xMove viewport.
	   Adding or subtracting hsize from xMove has no effect on
	   what viewport we paint, but can make shorter paths. */
	if (xMoveAdd < -hsize / 2)
	    xMoveAdd += hsize;
	else if (xMoveAdd > hsize / 2)
	    xMoveAdd -= hsize;

	/* Paint the viewport. */
	xMove += xMoveAdd;

	sa.yRotate -= cs->invert * xMoveAdd * 360.0f / size;
	cubeMoveViewportAndPaint (s, &sa, transform, outputPtr, mask,
				  paintOrder, xMove);
	sa.yRotate += cs->invert * xMoveAdd * 360.0f / size;

	xMove -= xMoveAdd;

	/* do the same for an equally far viewport. */
	if (i == 0 || i * 2 == hsize)
	    continue;

	xMoveAdd = origXMoveAdd;	/* move to farthest viewport. */
	xMoveAdd -= iFirstSign * i;	/* move i more viewports to the
					   left / right (opposite side
					   from the one chosen first) */

	if (xMoveAdd < -hsize / 2)
	    xMoveAdd += hsize;
	else if (xMoveAdd > hsize / 2)
	    xMoveAdd -= hsize;

	xMove += xMoveAdd;

	sa.yRotate -= cs->invert * xMoveAdd * 360.0f / size;
	cubeMoveViewportAndPaint (s, &sa, transform, outputPtr, mask,
				  paintOrder, xMove);
	sa.yRotate += cs->invert * xMoveAdd * 360.0f / size;

	xMove -= xMoveAdd;
    }
}

static void
cubeGetRotation (CompScreen *s,
		 float	    *x,
		 float	    *v,
		 float      *progress)
{
    *x        = 0.0f;
    *v        = 0.0f;
    *progress = 0.0f;
}

static float
cubeGalaxyRandom (unsigned int *seed)
{
    *seed = (*seed * 1664525u) + 1013904223u;
    return (float) (*seed & 0x00ffffff) / 16777215.0f;
}

static void
cubeGalaxyDrawSolarSystems (CompScreen *s,
			    float	     pointScale)
{
    CUBE_SCREEN (s);

    const int systems = 6;
    unsigned int seed;
    int i, pass;

    /* Each system is deliberately deterministic.  The three passes make a
     * soft halo around the star without using a texture. */
    for (pass = 0; pass < 3; pass++)
    {
	seed = 0x91a7e31du;

	if (pass == 0)
	    glPointSize (11.0f * pointScale);
	else if (pass == 1)
	    glPointSize (5.5f * pointScale);
	else
	    glPointSize (2.8f * pointScale);

	glBegin (GL_POINTS);
	for (i = 0; i < systems; i++)
	{
	    float longitude = cubeGalaxyRandom (&seed) * 2.0f * M_PI;
	    float latitude = (cubeGalaxyRandom (&seed) - 0.5f) * 1.1f;
	    float distance = 0.52f + cubeGalaxyRandom (&seed) * 0.43f;
	    float temperature = cubeGalaxyRandom (&seed);
	    float xy = cosf (latitude) * distance;
	    float x = xy * cosf (longitude);
	    float y = sinf (latitude) * distance;
	    float z = xy * sinf (longitude);
	    float red, green, blue, alpha;

	    if (temperature < 0.22f)
	    {
		red = 0.45f;
		green = 0.68f;
		blue = 1.0f;
	    }
	    else if (temperature > 0.88f)
	    {
		red = 1.0f;
		green = 0.48f;
		blue = 0.16f;
	    }
	    else
	    {
		red = 1.0f;
		green = 0.88f;
		blue = 0.62f;
	    }

	    if (pass == 0)
		alpha = 0.035f;
	    else if (pass == 1)
		alpha = 0.16f;
	    else
		alpha = 0.95f;

	    glColor4f (red, green, blue, alpha);
	    glVertex3f (x, y, z);
	}
	glEnd ();
    }

    /* Three small planets orbit each sun.  Their integer phase multipliers
     * make the orbits loop cleanly when galaxyTime wraps around. */
    seed = 0x91a7e31du;
    glPointSize (2.0f * pointScale);
    glBegin (GL_POINTS);
    for (i = 0; i < systems; i++)
    {
	float longitude = cubeGalaxyRandom (&seed) * 2.0f * M_PI;
	float latitude = (cubeGalaxyRandom (&seed) - 0.5f) * 1.1f;
	float distance = 0.52f + cubeGalaxyRandom (&seed) * 0.43f;
	float temperature = cubeGalaxyRandom (&seed);
	float xy = cosf (latitude) * distance;
	float sx = xy * cosf (longitude);
	float sy = sinf (latitude) * distance;
	float sz = xy * sinf (longitude);
	int planet;

	(void) temperature;
	for (planet = 0; planet < 3; planet++)
	{
	    float orbit = 0.018f + planet * 0.014f +
		cubeGalaxyRandom (&seed) * 0.008f;
	    float phase = cs->galaxyTime * (planet + 2) +
		(float) i * 1.7f + (float) planet * 2.1f;
	    float tilt = 0.35f + cubeGalaxyRandom (&seed) * 0.45f;
	    float px = sx + cosf (phase) * orbit;
	    float py = sy + sinf (phase) * orbit * tilt;
	    float pz = sz + sinf (phase) * orbit;

	    if (planet == 0)
		glColor4f (0.78f, 0.36f, 0.12f, 0.9f);
	    else if (planet == 1)
		glColor4f (0.16f, 0.48f, 1.0f, 1.0f);
	    else
		glColor4f (0.82f, 0.72f, 0.42f, 0.85f);

	    glVertex3f (px, py, pz);

	    if (planet == 1)
	    {
		float moonPhase = phase * 2.0f + 0.8f;
		float moonOrbit = orbit * 1.7f;

		glColor4f (0.72f, 0.74f, 0.78f, 0.75f);
		glVertex3f (px + cosf (moonPhase) * moonOrbit,
			    py + sinf (moonPhase) * moonOrbit * 0.4f,
			    pz + sinf (moonPhase) * moonOrbit);
	    }
	}
    }
    glEnd ();
}

static void
cubePaintGalaxy (CompScreen *s,
		 float	      xRotate,
		 float	      vRotate)
{
    CUBE_SCREEN (s);

    const int backgroundStars = 260;
    const int dustCloudStars = 620;
    const int galaxyStars = 1100;
    const int galaxyArms = 4;
    const float radius = 1.12f;
    const float particleScale = MIN (4.0f,
				     MAX (0.35f, 1.0f + cs->zoom * 0.45f));
    /* galaxyTime is a slow 0..2*PI loop: one calm 360 degree revolution
     * takes about one minute. */
    const float galaxyRotation = cs->galaxyTime * (180.0f / M_PI);
    unsigned int seed;
    int i;

    screenLighting (s, FALSE);

    glPushAttrib (GL_ENABLE_BIT | GL_POINT_BIT | GL_COLOR_BUFFER_BIT |
		  GL_DEPTH_BUFFER_BIT);
    glPushMatrix ();

    /* The fixed seed keeps the sky perfectly stable.  Only the galaxy disk
     * below moves, so the scene has the parallax of a real night sky. */
    /* Use the same camera movement as the cube faces.  Otherwise zooming
     * would enlarge the windows while leaving the galaxy behind. */
    glTranslatef (0.0f, 0.0f, cs->zoom);
    glRotatef (90.0f + vRotate / 5.0f, 1.0f, 0.0f, 0.0f);
    glRotatef (xRotate, 0.0f, 0.0f, -1.0f);

    glDisable (GL_TEXTURE_2D);
    glDisable (GL_LIGHTING);
    glDisable (GL_CULL_FACE);
    glEnable (GL_BLEND);
    glEnable (GL_POINT_SMOOTH);
    glBlendFunc (GL_SRC_ALPHA, GL_ONE);
    glDepthMask (GL_FALSE);

    /* Distant stars scattered across the entire sky. */
    seed = 0x4f1bbcddu;
    glPointSize (1.0f * particleScale);
    glBegin (GL_POINTS);
    for (i = 0; i < backgroundStars; i++)
    {
	float z = cubeGalaxyRandom (&seed) * 2.0f - 1.0f;
	float angle = cubeGalaxyRandom (&seed) * 2.0f * M_PI;
	float xy = sqrtf (MAX (0.0f, 1.0f - z * z));
	float brightness = 0.25f + cubeGalaxyRandom (&seed) * 0.75f;
	float temperature = cubeGalaxyRandom (&seed);
	float red = temperature < 0.15f ? 0.55f : 0.75f;
	float green = temperature > 0.88f ? 0.58f : 0.78f;
	float blue = temperature > 0.88f ? 0.42f : 1.0f;

	glColor4f (red * brightness, green * brightness,
		   blue * brightness, 0.35f + 0.45f * brightness);
	glVertex3f (radius * xy * cosf (angle),
		    radius * z,
		    radius * xy * sinf (angle));
    }
    glEnd ();

    /* The Milky Way disk and all of its local systems rotate together. */
    glPushMatrix ();
    glRotatef (galaxyRotation, 0.0f, 1.0f, 0.0f);

    /* Faint blue and violet dust gives the spiral arms their cloudy depth. */
    seed = 0x72c4b91fu;
    glPointSize (2.6f * particleScale);
    glBegin (GL_POINTS);
    for (i = 0; i < dustCloudStars; i++)
    {
	float arm = (float) (i % galaxyArms);
	float distance = sqrtf (cubeGalaxyRandom (&seed));
	float angle = arm * 2.0f * M_PI / galaxyArms + distance * 5.2f;
	float spread = (cubeGalaxyRandom (&seed) - 0.5f) *
	    (0.12f + distance * 0.32f);
	float radial = 0.08f + distance * 0.94f;
	float x = cosf (angle + spread) * radial;
	float z = sinf (angle + spread) * radial;
	float y = (cubeGalaxyRandom (&seed) - 0.5f) *
	    (0.055f + distance * 0.20f);
	float cloud = cubeGalaxyRandom (&seed);

	glColor4f (0.025f + cloud * 0.04f,
		   0.06f + cloud * 0.08f,
		   0.18f + cloud * 0.18f,
		   0.018f + cloud * 0.045f);
	glVertex3f (x, y, z);
    }
    glEnd ();

    /* Thousands of stars form four loose spiral arms.  Their colors follow
     * stellar temperature: blue-white hot stars, white stars, and a few
     * orange giants. */
    seed = 0x1bd35a77u;
    glPointSize (1.6f * particleScale);
    glBegin (GL_POINTS);
    for (i = 0; i < galaxyStars; i++)
    {
	float arm = (float) (i % galaxyArms);
	float distance = sqrtf (cubeGalaxyRandom (&seed));
	float angle = arm * 2.0f * M_PI / galaxyArms + distance * 5.2f;
	float spread = (cubeGalaxyRandom (&seed) - 0.5f) *
	    (0.035f + distance * 0.16f);
	float radial = 0.12f + distance * 0.82f;
	float x = cosf (angle + spread) * radial;
	float z = sinf (angle + spread) * radial;
	float y = (cubeGalaxyRandom (&seed) - 0.5f) *
	    (0.018f + distance * 0.10f);
	float temperature = cubeGalaxyRandom (&seed);
	float red, green, blue;
	float opacity = 0.25f + 0.55f * cubeGalaxyRandom (&seed);

	if (temperature < 0.14f)
	{
	    red = 0.42f;
	    green = 0.66f;
	    blue = 1.0f;
	}
	else if (temperature > 0.91f)
	{
	    red = 1.0f;
	    green = 0.52f;
	    blue = 0.20f;
	}
	else
	{
	    red = 0.92f;
	    green = 0.88f;
	    blue = 0.78f;
	}

	glColor4f (red, green, blue, opacity);
	glVertex3f (x, y, z);
    }
    glEnd ();

    /* Dense, warm central bulge. */
    seed = 0x45d2a19bu;
    glPointSize (2.8f * particleScale);
    glBegin (GL_POINTS);
    for (i = 0; i < 180; i++)
    {
	float angle = cubeGalaxyRandom (&seed) * 2.0f * M_PI;
	float distance = sqrtf (cubeGalaxyRandom (&seed)) * 0.22f;
	float height = (cubeGalaxyRandom (&seed) - 0.5f) * 0.07f;

	glColor4f (1.0f, 0.42f + cubeGalaxyRandom (&seed) * 0.38f,
		   0.10f, 0.28f + cubeGalaxyRandom (&seed) * 0.52f);
	glVertex3f (cosf (angle) * distance, height,
		    sinf (angle) * distance);
    }
    glEnd ();

    cubeGalaxyDrawSolarSystems (s, particleScale);
    glPopMatrix ();
    glPopMatrix ();
    glPopAttrib ();
}

static void
cubeClearTargetOutput (CompScreen *s,
		       float	  xRotate,
		       float	  vRotate)
{
    CUBE_SCREEN (s);

    if (cs->opt[CUBE_SCREEN_OPTION_SKYDOME_GALAXY].value.b)
    {
	GLfloat clearColor[4];

	glGetFloatv (GL_COLOR_CLEAR_VALUE, clearColor);
	glClearColor (0.001f, 0.002f, 0.012f, 1.0f);
	clearTargetOutput (s->display, GL_COLOR_BUFFER_BIT);
	glClearColor (clearColor[0], clearColor[1], clearColor[2],
		      clearColor[3]);
	cubePaintGalaxy (s, xRotate, vRotate);
    }
    else if (cs->sky.name)
    {
	screenLighting (s, FALSE);

	glPushMatrix ();

	if (cs->opt[CUBE_SCREEN_OPTION_SKYDOME_ANIM].value.b &&
	    cs->grabIndex == 0)
	{
	    glRotatef (vRotate / 5.0f + 90.0f, 1.0f, 0.0f, 0.0f);
	    glRotatef (xRotate, 0.0f, 0.0f, -1.0f);
	}
	else
	{
	    glRotatef (90.0f, 1.0f, 0.0f, 0.0f);
	}

	glCallList (cs->skyListId);
	glPopMatrix ();
    }
    else
    {
	clearTargetOutput (s->display, GL_COLOR_BUFFER_BIT);
    }
}

static void
cubePaintTop (CompScreen	      *s,
	      const ScreenPaintAttrib *sAttrib,
	      const CompTransform     *transform,
	      CompOutput	      *output,
	      int		      size)
{
    ScreenPaintAttrib sa = *sAttrib;
    CompTransform     sTransform = *transform;

    CUBE_SCREEN (s);

    screenLighting (s, TRUE);

    glColor4us (cs->color[0], cs->color[1], cs->color[2], cs->desktopOpacity);

    glPushMatrix ();

    sa.yRotate += (360.0f / size) * (cs->xRotations + 1);
    if (!cs->opt[CUBE_SCREEN_OPTION_ADJUST_IMAGE].value.b)
	sa.yRotate -= (360.0f / size) * s->x;

    (*s->applyScreenTransform) (s, &sa, output, &sTransform);

    glLoadMatrixf (sTransform.m);
    glTranslatef (cs->outputXOffset, -cs->outputYOffset, 0.0f);
    glScalef (cs->outputXScale, cs->outputYScale, 1.0f);

    if (cs->desktopOpacity != OPAQUE)
    {
	screenTexEnvMode (s, GL_MODULATE);
	glEnable (GL_BLEND);
	glBlendFunc (GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    }

    glVertexPointer (3, GL_FLOAT, 0, cs->vertices);

    if (cs->invert == 1 && size == 4 && cs->texture.name)
    {
	glTexEnvf (GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_COMBINE);

	glTexEnvf (GL_TEXTURE_ENV, GL_COMBINE_RGB, GL_INTERPOLATE);
	glTexEnvf (GL_TEXTURE_ENV, GL_SOURCE0_RGB, GL_TEXTURE0);
	glTexEnvf (GL_TEXTURE_ENV, GL_SOURCE1_RGB, GL_PRIMARY_COLOR);
	glTexEnvf (GL_TEXTURE_ENV, GL_SOURCE2_RGB, GL_TEXTURE0);
	glTexEnvf (GL_TEXTURE_ENV, GL_OPERAND0_RGB, GL_SRC_COLOR);
	glTexEnvf (GL_TEXTURE_ENV, GL_OPERAND1_RGB, GL_SRC_COLOR);
	glTexEnvf (GL_TEXTURE_ENV, GL_OPERAND2_RGB, GL_SRC_ALPHA);

	glTexEnvf (GL_TEXTURE_ENV, GL_COMBINE_ALPHA, GL_REPLACE);
	glTexEnvf (GL_TEXTURE_ENV, GL_SOURCE0_ALPHA, GL_PREVIOUS);
	glTexEnvf (GL_TEXTURE_ENV, GL_OPERAND0_ALPHA, GL_SRC_ALPHA);

	enableTexture (s, &cs->texture, COMP_TEXTURE_FILTER_GOOD);
	glTexCoordPointer (2, GL_FLOAT, 0, cs->tc);
	glDrawArrays (GL_TRIANGLE_FAN, 0, cs->nVertices >> 1);
	disableTexture (s, &cs->texture);
	glDisableClientState (GL_TEXTURE_COORD_ARRAY);

	glTexEnvi (GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    }
    else
    {
	glDisableClientState (GL_TEXTURE_COORD_ARRAY);
	glDrawArrays (GL_TRIANGLE_FAN, 0, cs->nVertices >> 1);
    }

    glPopMatrix ();

    glColor4usv (defaultColor);
    glEnableClientState (GL_TEXTURE_COORD_ARRAY);

    screenTexEnvMode (s, GL_REPLACE);
    glDisable (GL_BLEND);
    glBlendFunc (GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
}

static void
cubePaintBottom (CompScreen		 *s,
		 const ScreenPaintAttrib *sAttrib,
		 const CompTransform	 *transform,
		 CompOutput		 *output,
		 int			 size)
{
    ScreenPaintAttrib sa = *sAttrib;
    CompTransform     sTransform = *transform;

    CUBE_SCREEN (s);

    screenLighting (s, TRUE);

    glColor4us (cs->color[0], cs->color[1], cs->color[2], cs->desktopOpacity);

    glPushMatrix ();

    sa.yRotate += (360.0f / size) * (cs->xRotations + 1);
    if (!cs->opt[CUBE_SCREEN_OPTION_ADJUST_IMAGE].value.b)
	sa.yRotate -= (360.0f / size) * s->x;

    (*s->applyScreenTransform) (s, &sa, output, &sTransform);

    glLoadMatrixf (sTransform.m);
    glTranslatef (cs->outputXOffset, -cs->outputYOffset, 0.0f);
    glScalef (cs->outputXScale, cs->outputYScale, 1.0f);

    if (cs->desktopOpacity != OPAQUE)
    {
	screenTexEnvMode (s, GL_MODULATE);
	glEnable (GL_BLEND);
	glBlendFunc (GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    }

    glVertexPointer (3, GL_FLOAT, 0, cs->vertices);

    glDrawArrays (GL_TRIANGLE_FAN, cs->nVertices >> 1,
		  cs->nVertices >> 1);

    glPopMatrix ();

    glColor4usv (defaultColor);
    glEnableClientState (GL_TEXTURE_COORD_ARRAY);

    screenTexEnvMode (s, GL_REPLACE);
    glDisable (GL_BLEND);
    glBlendFunc (GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
}

static void
cubePaintInside (CompScreen		 *s,
		 const ScreenPaintAttrib *sAttrib,
		 const CompTransform	 *transform,
		 CompOutput		 *output,
		 int			 size)
{
}

static void
cubeDrawKernelPlexus (float time,
                      float audioLevel,
                      float audioBass,
                      float audioTreble,
                      float audioBeat)
{
    enum { PLEXUS_NODES = 48 };
    float x[PLEXUS_NODES];
    float y[PLEXUS_NODES];
    float z[PLEXUS_NODES];
    int i, j;

    /* Uniform spherical distribution using the Fibonacci-sphere pattern. */
    for (i = 0; i < PLEXUS_NODES; i++)
    {
	float fraction = ((float) i + 0.5f) / PLEXUS_NODES;
	float latitude = acosf (1.0f - 2.0f * fraction);
	float longitude = (float) i * 2.399963f + time * 0.28f;
	float radius = 0.17f + 0.090f * audioBeat + 0.018f *
	    sinf (time * 1.5f + (float) i * 0.7f) +
	    0.010f * audioLevel + 0.008f * audioBass;
	float horizontal = sinf (latitude) * radius;

	x[i] = horizontal * cosf (longitude);
	y[i] = cosf (latitude) * radius;
	z[i] = horizontal * sinf (longitude);
    }

	glLineWidth (1.0f + 1.4f * audioTreble + 3.0f * audioBeat);
    glBegin (GL_LINES);
    for (i = 0; i < PLEXUS_NODES; i++)
	for (j = i + 1; j < PLEXUS_NODES; j++)
	{
	    float dx = x[i] - x[j];
	    float dy = y[i] - y[j];
	    float dz = z[i] - z[j];
	    float distance = dx * dx + dy * dy + dz * dz;

	    if (distance < 0.012f + 0.006f * audioLevel +
		0.012f * audioBeat)
	    {
		float alpha = 0.08f + 0.20f * audioLevel +
		    0.48f * audioBeat;
		glColor4f (0.0f + 0.20f * audioBeat, 1.0f,
			   0.10f + 0.80f * audioBeat, MIN (1.0f, alpha));
		glVertex3f (x[i], y[i], z[i]);
		glVertex3f (x[j], y[j], z[j]);
	    }
	}
    glEnd ();

	glPointSize (2.5f + 3.0f * audioTreble + 7.0f * audioBeat);
    glBegin (GL_POINTS);
    for (i = 0; i < PLEXUS_NODES; i++)
    {
	float alpha = 0.45f + 0.35f * audioBass + 0.45f * audioBeat;
	glColor4f (0.0f + 0.20f * audioBeat, 1.0f,
		   0.10f + 0.80f * audioBeat, MIN (1.0f, alpha));
	glVertex3f (x[i], y[i], z[i]);
    }
    glEnd ();
}

static void
cubeDrawKernelBeatPulse (float time,
                         float audioBeat,
                         float audioBass)
{
    int ring, i;

    if (audioBeat <= 0.001f)
	return;

    /* Expanding rings make the beat readable even when the music has little
     * treble.  They fade with the same envelope as the detected beat. */
    for (ring = 0; ring < 3; ring++)
    {
	float radius = 0.18f + (float) ring * 0.055f +
	    audioBeat * (0.07f + (float) ring * 0.085f) +
	    audioBass * 0.025f;
	float alpha = audioBeat * (0.42f - (float) ring * 0.09f);

	glLineWidth (1.2f + audioBeat * 2.5f - ring * 0.2f);
	glColor4f (0.05f, 0.85f + audioBeat * 0.15f,
		   0.50f + audioBeat * 0.50f, alpha);
	glBegin (GL_LINE_LOOP);
	for (i = 0; i < 48; i++)
	{
	    float angle = (float) i * 2.0f * M_PI / 48.0f +
		time * (0.12f + ring * 0.04f);

	    glVertex3f (cosf (angle) * radius,
			sinf (angle) * radius,
			sinf (angle * 2.0f + time) * 0.012f);
	}
	glEnd ();
    }

    /* Short radial flashes give the central orb a strong transient impact. */
    glLineWidth (1.0f + audioBeat * 2.0f);
    glBegin (GL_LINES);
    for (i = 0; i < 24; i++)
    {
	float angle = (float) i * 2.0f * M_PI / 24.0f - time * 0.18f;
	float inner = 0.16f + audioBeat * 0.025f;
	float outer = 0.23f + audioBeat * (0.22f + audioBass * 0.08f);

	glColor4f (0.20f, 1.0f, 0.65f, audioBeat * 0.45f);
	glVertex3f (cosf (angle) * inner, sinf (angle) * inner, 0.0f);
	glColor4f (0.70f, 1.0f, 0.90f, audioBeat * 0.08f);
	glVertex3f (cosf (angle) * outer, sinf (angle) * outer, 0.0f);
	}
    glEnd ();

    glPointSize (6.0f + audioBeat * 12.0f);
    glColor4f (0.45f, 1.0f, 0.82f, audioBeat * 0.42f);
    glBegin (GL_POINTS);
    glVertex3f (0.0f, 0.0f, 0.0f);
    glEnd ();
}

static void
cubePaintKernel (CompScreen              *s,
		 const ScreenPaintAttrib *sAttrib,
		 const CompTransform     *transform,
		 CompOutput              *output)
{
    CompTransform kTransform = *transform;
    float audioLevel;
    float audioBass;
    float audioTreble;
    float audioBeat;
    float kernelScale;

    CUBE_SCREEN (s);

    (*s->applyScreenTransform) (s, sAttrib, output, &kTransform);

	audioLevel = MIN (1.0f, cs->audioLevel * 8.0f);
	audioBass = MIN (1.0f, cs->audioBass * 10.0f);
	audioBeat = cs->audioBeat;
	/* Keep the idle size, then add a clearly visible transient expansion. */
	kernelScale = 0.35f + 0.45f * audioLevel + 0.25f * audioBass +
	    0.55f * audioBeat;

	glPushAttrib (GL_ENABLE_BIT | GL_LINE_BIT | GL_POINT_BIT |
		  GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glPushMatrix ();
    glLoadMatrixf (kTransform.m);
	glScalef (kernelScale, kernelScale, kernelScale);

    glDisable (GL_TEXTURE_2D);
    glDisable (GL_LIGHTING);
    glDisable (GL_CULL_FACE);
    glDepthMask (GL_FALSE);
    glEnable (GL_BLEND);
    glEnable (GL_POINT_SMOOTH);
    glBlendFunc (GL_SRC_ALPHA, GL_ONE);

	audioTreble = MIN (1.0f, cs->audioTreble * 8.0f);

	/* Green plexus network reacting to the audio signal. */
	cubeDrawKernelPlexus (cs->kernelTime, audioLevel, audioBass,
			      audioTreble, audioBeat);
	cubeDrawKernelBeatPulse (cs->kernelTime, audioBeat, audioBass);

    glPopMatrix ();
    glPopAttrib ();
}

static void
cubeEnableOutputClipping (CompScreen	      *s,
			  const CompTransform *transform,
			  Region	      region,
			  CompOutput	      *output)
{
    CUBE_SCREEN (s);

    if (cs->rotationState != RotationNone)
    {
	glPushMatrix ();
	glLoadMatrixf (transform->m);
	glTranslatef (cs->outputXOffset, -cs->outputYOffset, 0.0f);
	glScalef (cs->outputXScale, cs->outputYScale, 1.0f);

	if (cs->invert == 1)
	{
	    GLdouble clipPlane0[] = {  1.0, 0.0, 0.5 / cs->distance, 0.0 };
	    GLdouble clipPlane1[] = {  -1.0,  0.0, 0.5 / cs->distance, 0.0 };
	    GLdouble clipPlane2[] = {  0.0,  -1.0, 0.5 / cs->distance, 0.0 };
	    GLdouble clipPlane3[] = { 0.0,  1.0, 0.5 / cs->distance, 0.0 };
	    glClipPlane (GL_CLIP_PLANE0, clipPlane0);
	    glClipPlane (GL_CLIP_PLANE1, clipPlane1);
	    glClipPlane (GL_CLIP_PLANE2, clipPlane2);
	    glClipPlane (GL_CLIP_PLANE3, clipPlane3);
	}
	else
	{
	    GLdouble clipPlane0[] = {  -1.0, 0.0, -0.5 / cs->distance, 0.0 };
	    GLdouble clipPlane1[] = {  1.0,  0.0, -0.5 / cs->distance, 0.0 };
	    GLdouble clipPlane2[] = {  0.0,  1.0, -0.5 / cs->distance, 0.0 };
	    GLdouble clipPlane3[] = { 0.0,  -1.0, -0.5 / cs->distance, 0.0 };
	    glClipPlane (GL_CLIP_PLANE0, clipPlane0);
	    glClipPlane (GL_CLIP_PLANE1, clipPlane1);
	    glClipPlane (GL_CLIP_PLANE2, clipPlane2);
	    glClipPlane (GL_CLIP_PLANE3, clipPlane3);
	}

	glEnable (GL_CLIP_PLANE0);
	glEnable (GL_CLIP_PLANE1);
	glEnable (GL_CLIP_PLANE2);
	glEnable (GL_CLIP_PLANE3);

	glPopMatrix ();
    }
    else
    {
	UNWRAP (cs, s, enableOutputClipping);
	(*s->enableOutputClipping) (s, transform, region, output);
	WRAP (cs, s, enableOutputClipping, cubeEnableOutputClipping);
    }
}

static void
cubePaintViewport (CompScreen              *s,
		   const ScreenPaintAttrib *sAttrib,
		   const CompTransform     *transform,
		   Region                  region,
		   CompOutput              *output,
		   unsigned int            mask)
{
    (*s->paintTransformedOutput) (s, sAttrib, transform, region, output, mask);
}

static void
cubePaintTransformedOutput (CompScreen		    *s,
			    const ScreenPaintAttrib *sAttrib,
			    const CompTransform	    *transform,
			    Region		    region,
			    CompOutput		    *outputPtr,
			    unsigned int	    mask)
{
    ScreenPaintAttrib sa = *sAttrib;
    float	      xRotate, vRotate, progress;
    int		      hsize;
    float	      size;
    GLenum            filter = s->display->textureFilter;
    PaintOrder        paintOrder;
    Bool              wasCulled = FALSE;
    Bool              paintCaps;
    int               cullNorm, cullInv;
    int               output = 0;

    CUBE_SCREEN (s);

    output = (outputPtr->id != ~0) ? outputPtr->id : 0;

    if (((outputPtr->id != ~0) && cs->recalcOutput) ||
	((outputPtr->id == ~0) && !cs->recalcOutput && cs->nOutput > 1))
    {
	cs->recalcOutput = (outputPtr->id == ~0);
	cs->nOutput      = 1;
	cubeUpdateGeometry (s, s->hsize, cs->invert);
    }

    hsize = s->hsize * cs->nOutput;
    size  = hsize;

    glGetIntegerv (GL_CULL_FACE_MODE, &cullNorm);
    cullInv   = (cullNorm == GL_BACK)? GL_FRONT : GL_BACK;
    wasCulled = glIsEnabled (GL_CULL_FACE);

    if (!cs->fullscreenOutput)
    {
	cs->outputXScale = (float) s->width / outputPtr->width;
	cs->outputYScale = (float) s->height / outputPtr->height;

	cs->outputXOffset =
	    (s->width / 2.0f -
	     (outputPtr->region.extents.x1 +
	      outputPtr->region.extents.x2) / 2.0f) /
	    (float) outputPtr->width;

	cs->outputYOffset =
	    (s->height / 2.0f -
	     (outputPtr->region.extents.y1 +
	      outputPtr->region.extents.y2) / 2.0f) /
	    (float) outputPtr->height;
    }
    else
    {
	cs->outputXScale  = 1.0f;
	cs->outputYScale  = 1.0f;
	cs->outputXOffset = 0.0f;
	cs->outputYOffset = 0.0f;
    }

    (*cs->getRotation) (s, &xRotate, &vRotate, &progress);

    sa.xRotate += xRotate;
    sa.vRotate += vRotate;

    if (!cs->cleared[output])
    {
	float rRotate;

	rRotate = xRotate - ((s->x *360.0f) / s->hsize);

	(*cs->clearTargetOutput) (s, rRotate, vRotate);
	cs->cleared[output] = TRUE;
    }

    mask &= ~PAINT_SCREEN_CLEAR_MASK;

    UNWRAP (cs, s, paintTransformedOutput);

    if (cs->grabIndex)
    {
	sa.vRotate = 0.0f;

	size += cs->unfold * 8.0f;
	size += powf (cs->unfold, 6) * 64.0;
	size += powf (cs->unfold, 16) * 8192.0;

	sa.zTranslate = -cs->invert * (0.5f / tanf (M_PI / size));

	/* distance we move the camera back when unfolding the cube.
	   currently hardcoded to 1.5 but it should probably be optional. */
	sa.zCamera -= cs->unfold * 1.5f;
    }
    else
    {
	if (vRotate > 100.0f)
	    sa.vRotate = 100.0f;
	else if (vRotate < -100.0f)
	    sa.vRotate = -100.0f;
	else
	    sa.vRotate = vRotate;

	sa.zTranslate = -cs->invert * cs->distance;
    }

    /* A positive zoom moves the camera closer to the cube.  This must be
       applied for both cube's own grab and rotate's mouse grab. */
    if (cubeIsActive (s))
	sa.zCamera += cs->zoom;

    if (sa.xRotate > 0.0f)
	cs->xRotations = (int) (hsize * sa.xRotate + 180.0f) / 360.0f;
    else
	cs->xRotations = (int) (hsize * sa.xRotate - 180.0f) / 360.0f;

    sa.xRotate -= (360.0f * cs->xRotations) / hsize;
    sa.xRotate *= cs->invert;

    sa.xRotate = sa.xRotate / size * hsize;

    if (cs->grabIndex && cs->opt[CUBE_SCREEN_OPTION_MIPMAP].value.b)
	s->display->textureFilter = GL_LINEAR_MIPMAP_LINEAR;

    if (cs->invert == 1)
    {
	/* Outside cube - start with FTB faces */
	paintOrder = FTB;
	glCullFace (cullInv);
    }
    else
    {
	/* Inside cube - start with BTF faces */
	paintOrder = BTF;
    }

    if (cs->invert == -1 || cs->paintAllViewports)
	cubePaintAllViewports (s, &sa, transform, region, outputPtr,
			       mask, cs->xRotations, size, hsize, paintOrder);

    glCullFace (cullNorm);

    if (wasCulled && cs->paintAllViewports)
	glDisable (GL_CULL_FACE);

    paintCaps = !cs->grabIndex && (hsize > 2) && !cs->capsPainted[output] &&
	        (cs->invert != 1 || cs->desktopOpacity != OPAQUE ||
		 cs->paintAllViewports || sa.vRotate != 0.0f ||
		 sa.yTranslate != 0.0f);

    if (paintCaps)
    {
	Bool topDir, bottomDir, allCaps;

	static CompVector top[3] = { { .v = { 0.5, 0.5,  0.0, 1.0} },
				     { .v = { 0.0, 0.5, -0.5, 1.0} },
				     { .v = { 0.0, 0.5,  0.0, 1.0} } };
	static CompVector bottom[3] = { { .v = { 0.5, -0.5,  0.0, 1.0} },
			                { .v = { 0.0, -0.5, -0.5, 1.0} },
					{ .v = { 0.0, -0.5,  0.0, 1.0} } };

	topDir    = (*cs->checkOrientation) (s, &sa, transform, outputPtr, top);
	bottomDir = (*cs->checkOrientation) (s, &sa, transform,
					     outputPtr, bottom);

	cs->capsPainted[output] = TRUE;

	allCaps = cs->paintAllViewports || cs->invert != 1;

	if (topDir && bottomDir)
	{
	    glNormal3f (0.0f, -1.0f, 0.0f);
	    if (allCaps)
	    {
		(*cs->paintBottom) (s, &sa, transform, outputPtr, hsize);
		glNormal3f (0.0f, 0.0f, -1.0f);
		(*cs->paintInside) (s, &sa, transform, outputPtr, hsize);
		glNormal3f (0.0f, -1.0f, 0.0f);
	    }
	    (*cs->paintTop) (s, &sa, transform, outputPtr, hsize);
	}
	else if (!topDir && !bottomDir)
	{
	    glNormal3f (0.0f, 1.0f, 0.0f);
	    if (allCaps)
	    {
		(*cs->paintTop) (s, &sa, transform, outputPtr, hsize);
		glNormal3f (0.0f, 0.0f, -1.0f);
		(*cs->paintInside) (s, &sa, transform, outputPtr, hsize);
		glNormal3f (0.0f, 1.0f, 0.0f);
	    }
	    (*cs->paintBottom) (s, &sa, transform, outputPtr, hsize);
	}
	else if (allCaps)
	{
	    glNormal3f (0.0f, 1.0f, 0.0f);
	    (*cs->paintTop) (s, &sa, transform, outputPtr, hsize);
	    glNormal3f (0.0f, -1.0f, 0.0f);
	    (*cs->paintBottom) (s, &sa, transform, outputPtr, hsize);
	    glNormal3f (0.0f, 0.0f, -1.0f);
	    (*cs->paintInside) (s, &sa, transform, outputPtr, hsize);
	}
	glNormal3f (0.0f, 0.0f, -1.0f);
    }

    if (wasCulled)
	glEnable (GL_CULL_FACE);

    if (cs->invert == 1)
    {
	/* Outside cube - continue with BTF faces */
	paintOrder = BTF;
    }
    else
    {
	/* Inside cube - continue with FTB faces */
	paintOrder = FTB;
	glCullFace (cullInv);
    }

    if (cs->invert == 1 || cs->paintAllViewports)
	cubePaintAllViewports (s, &sa, transform, region,
			       outputPtr, mask, cs->xRotations,
			       size, hsize, paintOrder);

    if (cubeIsActive (s))
	cubePaintKernel (s, &sa, transform, outputPtr);

    glCullFace (cullNorm);

    s->display->textureFilter = filter;

    WRAP (cs, s, paintTransformedOutput, cubePaintTransformedOutput);
}

static Bool
cubePaintWindow (CompWindow		  *w,
		 const WindowPaintAttrib  *attrib,
		 const CompTransform	  *transform,
		 Region			  region,
		 unsigned int		  mask)
{
    Bool       status;
    CompScreen *s = w->screen;
    CUBE_SCREEN (s);

    if ((w->type & CompWindowTypeDesktopMask) &&
	(attrib->opacity != cs->desktopOpacity))
    {
	WindowPaintAttrib wAttrib = *attrib;

	wAttrib.opacity = cs->desktopOpacity;

	UNWRAP (cs, s, paintWindow);
	status = (*s->paintWindow) (w, &wAttrib, transform, region, mask);
	WRAP (cs, s, paintWindow, cubePaintWindow);
    }
    else
    {
	UNWRAP (cs, s, paintWindow);
	status = (*s->paintWindow) (w, attrib, transform, region, mask);
	WRAP (cs, s, paintWindow, cubePaintWindow);
    }

    /* The desktop is painted before normal windows.  Draw the ambient
     * kernel immediately after it so windows occlude it naturally. */
    if (!cubeIsActive (s) && (w->type & CompWindowTypeDesktopMask))
	cubePaintKernel (s, &defaultScreenPaintAttrib, transform,
			 &s->outputDev[s->currentOutputDev]);

    return status;
}

static void
cubeInitWindowWalker (CompScreen *s, CompWalker* walker)
{
    CUBE_SCREEN (s);

    UNWRAP (cs, s, initWindowWalker);
    (*s->initWindowWalker) (s, walker);
    WRAP (cs, s, initWindowWalker, cubeInitWindowWalker);

    if (cs->paintOrder == FTB)
    {
	WalkInitProc tmpInit = walker->first;
	WalkStepProc tmpStep = walker->next;

	walker->first = walker->last;
	walker->last = tmpInit;

	walker->next = walker->prev;
	walker->prev = tmpStep;
    }
}

static void
cubeApplyScreenTransform (CompScreen		  *s,
			  const ScreenPaintAttrib *sAttrib,
			  CompOutput		  *output,
			  CompTransform	          *transform)
{
    CUBE_SCREEN (s);

    matrixTranslate (transform, cs->outputXOffset, -cs->outputYOffset, 0.0f);
    matrixScale (transform, cs->outputXScale, cs->outputYScale, 1.0f);

    UNWRAP (cs, s, applyScreenTransform);
    (*s->applyScreenTransform) (s, sAttrib, output, transform);
    WRAP (cs, s, applyScreenTransform, cubeApplyScreenTransform);

    matrixScale (transform, 1.0f / cs->outputXScale,
		 1.0f / cs->outputYScale, 1.0f);
    matrixTranslate (transform, -cs->outputXOffset, cs->outputYOffset, 0.0f);
}

static Bool
cubeUnfold (CompDisplay     *d,
	    CompAction      *action,
	    CompActionState state,
	    CompOption      *option,
	    int		    nOption)
{
    CompScreen *s;
    Window     xid;

    xid = getIntOptionNamed (option, nOption, "root", 0);

    s = findScreenAtDisplay (d, xid);
    if (s)
    {
	CUBE_SCREEN (s);

	if (s->hsize * cs->nOutput < 4)
	    return FALSE;

	if (otherScreenGrabExist (s, "rotate", "switcher", "cube", NULL))
	    return FALSE;

	if (!cs->grabIndex)
	    cs->grabIndex = pushScreenGrab (s, s->invisibleCursor, "cube");

	if (cubeIsActive (s))
	{
	    cs->unfolded = TRUE;
	    damageScreen (s);
	}

	if (state & CompActionStateInitButton)
	    action->state |= CompActionStateTermButton;

	if (state & CompActionStateInitKey)
	    action->state |= CompActionStateTermKey;
    }

    return FALSE;
}

static Bool
cubeFold (CompDisplay     *d,
	  CompAction      *action,
	  CompActionState state,
	  CompOption      *option,
	  int		  nOption)
{
    CompScreen *s;
    Window     xid;

    xid = getIntOptionNamed (option, nOption, "root", 0);

    for (s = d->screens; s; s = s->next)
    {
	CUBE_SCREEN (s);

	if (xid && s->root != xid)
	    continue;

	if (cubeIsActive (s))
	{
	    cs->unfolded = FALSE;
	    cs->zoomTarget = 0.0f;
	    damageScreen (s);
	}
    }

    action->state &= ~(CompActionStateTermButton | CompActionStateTermKey);

    return FALSE;
}

static Bool
cubeToggle (CompDisplay     *d,
	    CompAction      *action,
	    CompActionState state,
	    CompOption      *option,
	    int              nOption)
{
    CompScreen *s;
    Window xid;

    xid = getIntOptionNamed (option, nOption, "root", 0);
    s = findScreenAtDisplay (d, xid);
    if (!s)
	return FALSE;

    CUBE_SCREEN (s);

    if (cs->grabIndex)
    {
	cs->unfolded = FALSE;
	cs->zoomTarget = 0.0f;
	damageScreen (s);
	return FALSE;
    }

    if (s->hsize * cs->nOutput < 4 ||
	otherScreenGrabExist (s, "rotate", "switcher", "cube", NULL))
	return FALSE;

    cs->grabIndex = pushScreenGrab (s, s->invisibleCursor, "cube");
    if (cs->grabIndex)
    {
	cs->unfolded = TRUE;
	cs->zoomTarget = 0.0f;
	damageScreen (s);
    }

    return FALSE;
}

static Bool
cubeNextImage (CompDisplay     *d,
	       CompAction      *action,
	       CompActionState state,
	       CompOption      *option,
	       int	       nOption)
{
    CompScreen *s;
    Window     xid;

    xid = getIntOptionNamed (option, nOption, "root", 0);

    s = findScreenAtDisplay (d, xid);
    if (s)
    {
	int imgNFile;

	CUBE_SCREEN (s);

	imgNFile = cs->opt[CUBE_SCREEN_OPTION_IMAGES].value.list.nValue;
	if (imgNFile)
	{
	    cubeLoadImg (s, (cs->imgCurFile + 1) % imgNFile);
	    damageScreen (s);
	}
    }

    return FALSE;
}

static Bool
cubePrevImage (CompDisplay     *d,
	       CompAction      *action,
	       CompActionState state,
	       CompOption      *option,
	       int	       nOption)
{
    CompScreen *s;
    Window     xid;

    xid = getIntOptionNamed (option, nOption, "root", 0);

    s = findScreenAtDisplay (d, xid);
    if (s)
    {
	int imgNFile;

	CUBE_SCREEN (s);

	imgNFile = cs->opt[CUBE_SCREEN_OPTION_IMAGES].value.list.nValue;
	if (imgNFile)
	{
	    cubeLoadImg (s, (cs->imgCurFile - 1 + imgNFile) % imgNFile);
	    damageScreen (s);
	}
    }

    return FALSE;
}

static Bool
cubeZoomReset (CompDisplay *d, CompAction *action, CompActionState state,
	       CompOption *option, int nOption)
{
    CompScreen *s;
    Window xid = getIntOptionNamed (option, nOption, "root", 0);

    s = findScreenAtDisplay (d, xid);
    if (s)
    {
	CUBE_SCREEN (s);
	if (cubeIsActive (s))
	{
	    cs->zoomTarget = 0.0f;
	    damageScreen (s);
	}
    }
    return FALSE;
}

static void
cubeOutputChangeNotify (CompScreen *s)
{
    CUBE_SCREEN (s);

    cubeUpdateOutputs (s);
    cubeUpdateGeometry (s, s->hsize, cs->invert);

    if (cs->opt[CUBE_SCREEN_OPTION_IMAGES].value.list.nValue)
	cubeLoadImg (s, cs->imgCurFile);

    UNWRAP (cs, s, outputChangeNotify);
    (*s->outputChangeNotify) (s);
    WRAP (cs, s, outputChangeNotify, cubeOutputChangeNotify);
}

static void
cubeHandleEvent (CompDisplay *d, XEvent *event)
{
    if (event->type == ButtonPress &&
	(event->xbutton.button == Button4 || event->xbutton.button == Button5))
    {
	CompScreen *s = findScreenAtDisplay (d, event->xbutton.root);

	if (s && cubeIsActive (s))
	{
	    CUBE_SCREEN (s);

	    if (event->xbutton.button == Button4)
		cs->zoomTarget += 0.25f;
	    else
		cs->zoomTarget -= 0.25f;

	    damageScreen (s);
	}
    }

    if (event->type == KeyRelease)
    {
	KeySym keysym = XLookupKeysym (&event->xkey, 0);

	if (keysym == XK_Control_L || keysym == XK_Control_R ||
	    keysym == XK_Alt_L || keysym == XK_Alt_R ||
	    keysym == XK_Meta_L || keysym == XK_Meta_R)
	{
	    CompScreen *s = findScreenAtDisplay (d, event->xkey.root);

	    if (s && cubeIsActive (s))
	    {
		CUBE_SCREEN (s);
		cs->zoomTarget = 0.0f;
		damageScreen (s);
	    }
	}
    }

    CUBE_DISPLAY (d);
    UNWRAP (cd, d, handleEvent);
    (*d->handleEvent) (d, event);
    WRAP (cd, d, handleEvent, cubeHandleEvent);
}

static Bool
cubeSetOptionForPlugin (CompObject      *o,
			const char      *plugin,
			const char      *name,
			CompOptionValue *value)
{
    Bool status;

    CUBE_CORE (&core);

    UNWRAP (cc, &core, setOptionForPlugin);
    status = (*core.setOptionForPlugin) (o, plugin, name, value);
    WRAP (cc, &core, setOptionForPlugin, cubeSetOptionForPlugin);

    if (status && o->type == COMP_OBJECT_TYPE_SCREEN)
    {
	if (strcmp (plugin, "core") == 0 && strcmp (name, "hsize") == 0)
	{
	    CompScreen *s = (CompScreen *) o;

	    CUBE_SCREEN (s);

	    cubeUpdateGeometry (s, s->hsize, cs->invert);
	}
    }

    return status;
}

static CompOption *
cubeGetDisplayOptions (CompPlugin  *plugin,
		       CompDisplay *display,
		       int	   *count)
{
    CUBE_DISPLAY (display);

    *count = NUM_OPTIONS (cd);
    return cd->opt;
}

static Bool
cubeSetDisplayOption (CompPlugin      *plugin,
		      CompDisplay     *display,
		      const char      *name,
		      CompOptionValue *value)
{
    CompOption *o;
    int	       index;

    CUBE_DISPLAY (display);

    o = compFindOption (cd->opt, NUM_OPTIONS (cd), name, &index);
    if (!o)
	return FALSE;

    switch (index) {
    case CUBE_DISPLAY_OPTION_ABI:
    case CUBE_DISPLAY_OPTION_INDEX:
	break;
    default:
	return compSetDisplayOption (display, o, value);
    }

    return FALSE;
}

static Bool
cubeInitCore (CompPlugin *p,
	      CompCore   *c)
{
    CubeCore *cc;

    if (!checkPluginABI ("core", CORE_ABIVERSION))
	return FALSE;

    cc = malloc (sizeof (CubeCore));
    if (!cc)
	return FALSE;

    cubeDisplayPrivateIndex = allocateDisplayPrivateIndex ();
    if (cubeDisplayPrivateIndex < 0)
    {
	free (cc);
	return FALSE;
    }

    WRAP (cc, &core, setOptionForPlugin, cubeSetOptionForPlugin);

    c->base.privates[cubeCorePrivateIndex].ptr = cc;

    return TRUE;
}

static void
cubeFiniCore (CompPlugin *p,
	      CompCore   *c)
{
    CUBE_CORE (c);

    UNWRAP (cc, &core, setOptionForPlugin);

    freeDisplayPrivateIndex (cubeDisplayPrivateIndex);

    free (cc);
}

static const CompMetadataOptionInfo cubeDisplayOptionInfo[] = {
    { "abi", "int", 0, 0, 0 },
    { "index", "int", 0, 0, 0 },
    { "unfold_key", "key", 0, cubeUnfold, cubeFold },
    { "next_slide_key", "key", "<passive_grab>false</passive_grab>",
      cubeNextImage, 0 },
    { "prev_slide_key", "key", "<passive_grab>false</passive_grab>",
      cubePrevImage, 0 },
    { "zoom_reset_key", "key", "<passive_grab>false</passive_grab>",
      cubeZoomReset, 0 },
    { "toggle_button", "button", "<passive_grab>false</passive_grab>",
      cubeToggle, 0 }
};

static Bool
cubeInitDisplay (CompPlugin  *p,
		 CompDisplay *d)
{
    CubeDisplay *cd;

    cd = malloc (sizeof (CubeDisplay));
    if (!cd)
	return FALSE;

    if (!compInitDisplayOptionsFromMetadata (d,
					     &cubeMetadata,
					     cubeDisplayOptionInfo,
					     cd->opt,
					     CUBE_DISPLAY_OPTION_NUM))
    {
	free (cd);
	return FALSE;
    }

    cd->opt[CUBE_DISPLAY_OPTION_ABI].value.i   = CUBE_ABIVERSION;
    cd->opt[CUBE_DISPLAY_OPTION_INDEX].value.i = cubeDisplayPrivateIndex;

    cd->screenPrivateIndex = allocateScreenPrivateIndex (d);
    if (cd->screenPrivateIndex < 0)
    {
	compFiniDisplayOptions (d, cd->opt, CUBE_DISPLAY_OPTION_NUM);
	free (cd);
	return FALSE;
    }

    d->base.privates[cubeDisplayPrivateIndex].ptr = cd;

    WRAP (cd, d, handleEvent, cubeHandleEvent);

    return TRUE;
}

static void
cubeFiniDisplay (CompPlugin  *p,
		 CompDisplay *d)
{
    CUBE_DISPLAY (d);

    UNWRAP (cd, d, handleEvent);

    freeScreenPrivateIndex (d, cd->screenPrivateIndex);

    compFiniDisplayOptions (d, cd->opt, CUBE_DISPLAY_OPTION_NUM);

    free (cd);
}

static const CompMetadataOptionInfo cubeScreenOptionInfo[] = {
    { "color", "color", 0, 0, 0 },
    { "in", "bool", 0, 0, 0 },
    { "scale_image", "bool", 0, 0, 0 },
    { "images", "list", "<type>string</type>", 0, 0 },
    { "skydome", "bool", 0, 0, 0 },
    { "skydome_image", "string", 0, 0, 0 },
    { "skydome_animated", "bool", 0, 0, 0 },
    { "skydome_galaxy", "bool", 0, 0, 0 },
    { "skydome_gradient_start_color", "color", 0, 0, 0 },
    { "skydome_gradient_end_color", "color", 0, 0, 0 },
    { "acceleration", "float", "<min>1.0</min>", 0, 0 },
    { "speed", "float", "<min>0.1</min>", 0, 0 },
    { "timestep", "float", "<min>0.1</min>", 0, 0 },
    { "mipmap", "bool", 0, 0, 0 },
    { "adjust_image", "bool", 0, 0, 0 },
    { "active_opacity", "float", "<min>0.0</min><max>100.0</max>", 0, 0 },
    { "inactive_opacity", "float", "<min>0.0</min><max>100.0</max>", 0, 0 },
    { "transparent_manual_only", "bool", 0, 0, 0 },
    { "multioutput_mode", "int", "<min>0</min><max>2</max>", 0, 0 }
};

static Bool
cubeInitScreen (CompPlugin *p,
		CompScreen *s)
{
    CubeScreen *cs;

    CUBE_DISPLAY (s->display);

    cs = malloc (sizeof (CubeScreen));
    if (!cs)
	return FALSE;

    if (!compInitScreenOptionsFromMetadata (s,
					    &cubeMetadata,
					    cubeScreenOptionInfo,
					    cs->opt,
					    CUBE_SCREEN_OPTION_NUM))
    {
	free (cs);
	return FALSE;
    }

    cs->pw = 0;
    cs->ph = 0;

    cs->invert = 1;

    cs->tc[0] = cs->tc[1] = cs->tc[2] = cs->tc[3] = 0.0f;
    cs->tc[4] = cs->tc[5] = cs->tc[6] = cs->tc[7] = 0.0f;

    memcpy (cs->color, cs->opt[CUBE_SCREEN_OPTION_COLOR].value.c,
	    sizeof (cs->color));

    cs->nVertices = 0;
    cs->vertices  = NULL;

    cs->grabIndex = 0;

    cs->srcOutput = 0;

    cs->skyListId = 0;

    cs->getRotation	    = cubeGetRotation;
    cs->clearTargetOutput   = cubeClearTargetOutput;
    cs->paintTop            = cubePaintTop;
    cs->paintBottom         = cubePaintBottom;
    cs->paintInside         = cubePaintInside;
    cs->checkOrientation    = cubeCheckOrientation;
    cs->paintViewport       = cubePaintViewport;
    cs->shouldPaintViewport = cubeShouldPaintViewport;

    s->base.privates[cd->screenPrivateIndex].ptr = cs;

    initTexture (s, &cs->texture);
    initTexture (s, &cs->sky);

    cs->imgCurFile = 0;

    cs->unfolded = FALSE;
    cs->unfold   = 0.0f;

    cs->unfoldVelocity = 0.0f;

    cs->zoom       = 0.0f;
    cs->zoomTarget = 0.0f;
    cs->kernelTime = 0.0f;
    cs->galaxyTime = 0.0f;
    cs->audioPid = -1;
    cs->audioFd = -1;
    cs->audioLevel = 0.0f;
    cs->audioBass = 0.0f;
    cs->audioTreble = 0.0f;
    cs->audioPreviousSample = 0.0f;
    cs->audioLowpass = 0.0f;
    cs->audioBeat = 0.0f;
    cs->audioBeatAverage = 0.0f;
    cs->audioBeatCooldown = 0.0f;

    cs->paintAllViewports = FALSE;
    cs->fullscreenOutput  = TRUE;

    cs->outputXScale  = 1.0f;
    cs->outputYScale  = 1.0f;
    cs->outputXOffset = 0.0f;
    cs->outputYOffset = 0.0f;

    cs->rotationState = RotationNone;

    cs->desktopOpacity = OPAQUE;

    cs->lastOpacityIndex = CUBE_SCREEN_OPTION_INACTIVE_OPACITY;

    cs->moMode = cs->opt[CUBE_SCREEN_OPTION_MULTIOUTPUT_MODE].value.i;

    cs->recalcOutput = FALSE;

    memset (cs->cleared, 0, sizeof (cs->cleared));

    cubeUpdateOutputs (s);

    if (!cubeUpdateGeometry (s, s->hsize, cs->invert))
    {
	compFiniScreenOptions (s, cs->opt, CUBE_SCREEN_OPTION_NUM);
	free (cs);
	return FALSE;
    }

    cubeStartAudio (cs);

    if (cs->opt[CUBE_SCREEN_OPTION_IMAGES].value.list.nValue)
    {
	cubeLoadImg (s, cs->imgCurFile);
	damageScreen (s);
    }

    WRAP (cs, s, preparePaintScreen, cubePreparePaintScreen);
    WRAP (cs, s, donePaintScreen, cubeDonePaintScreen);
    WRAP (cs, s, paintScreen, cubePaintScreen);
    WRAP (cs, s, paintOutput, cubePaintOutput);
    WRAP (cs, s, paintTransformedOutput, cubePaintTransformedOutput);
    WRAP (cs, s, enableOutputClipping, cubeEnableOutputClipping);
    WRAP (cs, s, paintWindow, cubePaintWindow);
    WRAP (cs, s, applyScreenTransform, cubeApplyScreenTransform);
    WRAP (cs, s, outputChangeNotify, cubeOutputChangeNotify);
    WRAP (cs, s, initWindowWalker, cubeInitWindowWalker);

    return TRUE;
}

static void
cubeFiniScreen (CompPlugin *p,
		CompScreen *s)
{
    CUBE_SCREEN (s);

    cubeStopAudio (cs);

    if (cs->vertices)
	free (cs->vertices);

    if (cs->skyListId)
	glDeleteLists (cs->skyListId, 1);

    UNWRAP (cs, s, preparePaintScreen);
    UNWRAP (cs, s, donePaintScreen);
    UNWRAP (cs, s, paintScreen);
    UNWRAP (cs, s, paintOutput);
    UNWRAP (cs, s, paintTransformedOutput);
    UNWRAP (cs, s, enableOutputClipping);
    UNWRAP (cs, s, paintWindow);
    UNWRAP (cs, s, applyScreenTransform);
    UNWRAP (cs, s, outputChangeNotify);
    UNWRAP (cs, s, initWindowWalker);

    finiTexture (s, &cs->texture);
    finiTexture (s, &cs->sky);

    compFiniScreenOptions (s, cs->opt, CUBE_SCREEN_OPTION_NUM);

    free (cs);
}

static CompBool
cubeInitObject (CompPlugin *p,
		CompObject *o)
{
    static InitPluginObjectProc dispTab[] = {
	(InitPluginObjectProc) cubeInitCore,
	(InitPluginObjectProc) cubeInitDisplay,
	(InitPluginObjectProc) cubeInitScreen
    };

    RETURN_DISPATCH (o, dispTab, ARRAY_SIZE (dispTab), TRUE, (p, o));
}

static void
cubeFiniObject (CompPlugin *p,
		CompObject *o)
{
    static FiniPluginObjectProc dispTab[] = {
	(FiniPluginObjectProc) cubeFiniCore,
	(FiniPluginObjectProc) cubeFiniDisplay,
	(FiniPluginObjectProc) cubeFiniScreen
    };

    DISPATCH (o, dispTab, ARRAY_SIZE (dispTab), (p, o));
}

static CompOption *
cubeGetObjectOptions (CompPlugin *plugin,
		      CompObject *object,
		      int	 *count)
{
    static GetPluginObjectOptionsProc dispTab[] = {
	(GetPluginObjectOptionsProc) 0, /* GetCoreOptions */
	(GetPluginObjectOptionsProc) cubeGetDisplayOptions,
	(GetPluginObjectOptionsProc) cubeGetScreenOptions
    };

    *count = 0;
    RETURN_DISPATCH (object, dispTab, ARRAY_SIZE (dispTab),
		     (void *) count, (plugin, object, count));
}

static CompBool
cubeSetObjectOption (CompPlugin      *plugin,
		     CompObject      *object,
		     const char      *name,
		     CompOptionValue *value)
{
    static SetPluginObjectOptionProc dispTab[] = {
	(SetPluginObjectOptionProc) 0, /* SetCoreOption */
	(SetPluginObjectOptionProc) cubeSetDisplayOption,
	(SetPluginObjectOptionProc) cubeSetScreenOption
    };

    RETURN_DISPATCH (object, dispTab, ARRAY_SIZE (dispTab), FALSE,
		     (plugin, object, name, value));
}

static Bool
cubeInit (CompPlugin *p)
{
    if (!compInitPluginMetadataFromInfo (&cubeMetadata,
					 p->vTable->name,
					 cubeDisplayOptionInfo,
					 CUBE_DISPLAY_OPTION_NUM,
					 cubeScreenOptionInfo,
					 CUBE_SCREEN_OPTION_NUM))
	return FALSE;

    cubeCorePrivateIndex = allocateCorePrivateIndex ();
    if (cubeCorePrivateIndex < 0)
    {
	compFiniMetadata (&cubeMetadata);
	return FALSE;
    }

    compAddMetadataFromFile (&cubeMetadata, p->vTable->name);

    return TRUE;
}

static void
cubeFini (CompPlugin *p)
{
    freeCorePrivateIndex (cubeCorePrivateIndex);
    compFiniMetadata (&cubeMetadata);
}

static CompMetadata *
cubeGetMetadata (CompPlugin *plugin)
{
    return &cubeMetadata;
}

CompPluginVTable cubeVTable = {
    "cube",
    cubeGetMetadata,
    cubeInit,
    cubeFini,
    cubeInitObject,
    cubeFiniObject,
    cubeGetObjectOptions,
    cubeSetObjectOption
};

CompPluginVTable *
getCompPluginInfo20070830 (void)
{
    return &cubeVTable;
}
