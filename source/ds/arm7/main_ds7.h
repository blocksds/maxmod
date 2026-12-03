// SPDX-License-Identifier: ISC
//
// Copyright (c) 2008, Mukunda Johnson (mukunda@maxmod.org)
// Copyright (c) 2023, Lorenzooone (lollo.lollo.rbiz@gmail.com)

#ifndef MM_DS_ARM7_MAIN7_H__
#define MM_DS_ARM7_MAIN7_H__

#include <mm_mas.h>
#include <mm_types.h>

void mmInit7(void);
void mmLockChannelsQuick(mm_word);
void mmUnlockChannelsQuick(mm_word);
void mmGetMemoryBank(mm_word n_songs, mm_word n_samples, mm_addr bank);

mm_word *mppGetSampleNameList(void);
mm_word *mppGetModuleNameList(void);

#define NUM_CHANNELS            32
#define NUM_PHYS_CHANNELS       16
#define ALL_PHYS_CHANNELS_MASK  ((1 << NUM_PHYS_CHANNELS) - 1)
#define ALL_SOFT_CHANNELS_MASK  (~ALL_PHYS_CHANNELS_MASK)

#define MAXMOD_PROCESS_MESSAGES_ARM7    0x80D5BA07

mm_mas_ds_sample *mmGetSampleAddress(mm_word id);
uintptr_t mmGetModuleAddress(mm_word id);

#endif // MM_DS_ARM7_MAIN7_H__
