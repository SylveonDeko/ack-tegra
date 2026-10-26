/*
 * Copyright 2012 Red Hat Inc.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
 * THE COPYRIGHT HOLDER(S) OR AUTHOR(S) BE LIABLE FOR ANY CLAIM, DAMAGES OR
 * OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
 * ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 *
 * Authors: Ben Skeggs
 */
#include "nouveau_drv.h"
#include "nouveau_dma.h"
#include "nouveau_fence.h"

#include "nv50_display.h"

#include <nvif/class.h>
#include <nvif/push906f.h>

#include <nvhw/class/cl906f.h>
#include <nvhw/class/clb06f.h>
#include <nvhw/class/clc06f.h>

static void
nvc0_fence_mem_op(struct nouveau_channel *chan, u32 op)
{
	struct nvif_push *push = &chan->chan.push;

	if (chan->user.oclass >= PASCAL_CHANNEL_GPFIFO_A) {
		PUSH_MTHD(push, NVC06F, MEM_OP_A, 0,
				MEM_OP_B, 0,
				MEM_OP_C, 0,
				MEM_OP_D, NVVAL(NVC06F, MEM_OP_D, OPERATION, op));
	} else if (chan->user.oclass >= MAXWELL_CHANNEL_GPFIFO_A) {
		PUSH_MTHD(push, NVB06F, MEM_OP_C, 0,
				MEM_OP_D, NVVAL(NVB06F, MEM_OP_D, OPERATION, op));
	} else {
		PUSH_MTHD(push, NV906F, MEM_OP_A, 0,
				MEM_OP_B, NVVAL(NV906F, MEM_OP_B, OPERATION, op));
	}
}

static int
nvc0_fence_emit32(struct nouveau_channel *chan, u64 virtual, u32 sequence)
{
	struct nvif_push *push = &chan->chan.push;
	const bool flush = nouveau_cli_cache_sysmem(chan->cli);
	int ret = PUSH_WAIT(push, flush ? 13 : 6);
	if (ret == 0) {
		if (flush) {
			PUSH_MTHD(push, NV906F, SET_REFERENCE, 0);
			nvc0_fence_mem_op(chan, NV906F_MEM_OP_B_OPERATION_L2_FLUSH_DIRTY);
		}

		PUSH_MTHD(push, NV906F, SEMAPHOREA,
			  NVVAL(NV906F, SEMAPHOREA, OFFSET_UPPER, upper_32_bits(virtual)),

					SEMAPHOREB, lower_32_bits(virtual),
					SEMAPHOREC, sequence,

					SEMAPHORED,
			  NVDEF(NV906F, SEMAPHORED, OPERATION, RELEASE) |
			  NVDEF(NV906F, SEMAPHORED, RELEASE_WFI, EN) |
			  NVDEF(NV906F, SEMAPHORED, RELEASE_SIZE, 16BYTE),

					NON_STALL_INTERRUPT, 0);
		PUSH_KICK(push);
	}
	return ret;
}

int
nvc0_fence_invalidate_sysmem(struct nouveau_channel *chan)
{
	struct nvif_push *push = &chan->chan.push;
	int ret;

	if (!nouveau_cli_cache_sysmem(chan->cli))
		return 0;

	ret = PUSH_WAIT(push, 5);
	if (ret)
		return ret;

	nvc0_fence_mem_op(chan, NV906F_MEM_OP_B_OPERATION_L2_SYSMEM_INVALIDATE);
	PUSH_KICK(push);
	return 0;
}

static int
nvc0_fence_sync32(struct nouveau_channel *chan, u64 virtual, u32 sequence)
{
	struct nvif_push *push = &chan->chan.push;
	int ret = PUSH_WAIT(push, 5);
	if (ret == 0) {
		PUSH_MTHD(push, NV906F, SEMAPHOREA,
			  NVVAL(NV906F, SEMAPHOREA, OFFSET_UPPER, upper_32_bits(virtual)),

					SEMAPHOREB, lower_32_bits(virtual),
					SEMAPHOREC, sequence,

					SEMAPHORED,
			  NVDEF(NV906F, SEMAPHORED, OPERATION, ACQ_GEQ) |
			  NVDEF(NV906F, SEMAPHORED, ACQUIRE_SWITCH, ENABLED));
		PUSH_KICK(push);
	}
	return ret;
}

static int
nvc0_fence_context_new(struct nouveau_channel *chan)
{
	int ret = nv84_fence_context_new(chan);
	if (ret == 0) {
		struct nv84_fence_chan *fctx = chan->fence;
		fctx->base.emit32 = nvc0_fence_emit32;
		fctx->base.sync32 = nvc0_fence_sync32;
	}
	return ret;
}

int
nvc0_fence_create(struct nouveau_drm *drm)
{
	int ret = nv84_fence_create(drm);
	if (ret == 0) {
		struct nv84_fence_priv *priv = drm->fence;
		priv->base.context_new = nvc0_fence_context_new;
	}
	return ret;
}
