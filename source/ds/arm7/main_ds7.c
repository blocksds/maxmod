// SPDX-License-Identifier: ISC
//
// Copyright (c) 2008, Mukunda Johnson (mukunda@maxmod.org)
// Copyright (c) 2023, Lorenzooone (lollo.lollo.rbiz@gmail.com)
// Copyright (c) 2025, Antonio Niño Díaz

#include <nds.h>

#include <maxmod7.h>
#include <mm_mas.h>

#include "core/effect.h"
#include "core/mas.h"
#include "core/mixer.h"
#include "core/player_types.h"
#include "ds/arm7/comms_ds7.h"
#include "ds/arm7/main_ds7.h"
#include "ds/arm7/mixer.h"

static mm_word mmEventForwarder(mm_word, mm_word);
static void StopActiveChannel(mm_word);

#define INITIALIZED_VALUE 42
#define BASE_VOLUME 0x400
#define BASE_TEMPO 0x400
#define BASE_PITCH 0x400

// Number of modules in sound bank
static mm_word mmModuleCount;

// Number of samples in sound bank
static mm_word mmSampleCount;

// This is a pointer to an array of pointers. Each pointer points to a module in
// MAS format stored in main RAM, or to NULL if the module hasn't been loaded
// by mmLoad().
static mm_addr *mmModuleBank;

// Same as mmModuleBank, but for samples instead of modules. The MAS files it
// points to only contain one sample.
//
// mmSampleBank should start right after the end mmModuleBank. However, only the
// bottom 24 bits hold the address (minus 0x2000000). The top 8 bit are the
// number of times that the sample has been requested to be loaded (in case a
// sample is used by multiple modules).
static mm_word *mmSampleBank;

// Memory for module/active channels for NDS system
mm_module_channel mm_rds_pchannels[NUM_CHANNELS];
mm_active_channel mm_rds_achannels[NUM_CHANNELS];

// Variable that will be 'true' if we are ready for playback
static mm_byte mmInitialized;

// Returns true if the system is ready for playback
mm_bool mmIsInitialized(void)
{
    return mmInitialized == INITIALIZED_VALUE;
}

static void mmInitialize(mm_bool do_initialize)
{
    if (do_initialize)
        mmInitialized = INITIALIZED_VALUE;
    else
        mmInitialized = 0;
}

// Unlock audio channels so they can be used by the sequencer.
// Does not prevent this from working for MM_MODE_B.
void mmUnlockChannelsQuick(mm_word mask)
{
    mm_ch_mask |= mask;
}

// Unlock audio channels so they can be used by the sequencer.
void mmUnlockChannels(mm_word mask)
{
    // Can NOT unlock channels in mode b
    if (mm_mixing_mode == MM_MODE_B)
        return;

    mmUnlockChannelsQuick(mask);
}

// Lock audio channels to prevent the sequencer from using them.
// Does not Stop the channels themselves.
void mmLockChannelsQuick(mm_word mask)
{
     mm_ch_mask &= ~mask;
}

// Lock audio channels to prevent the sequencer from using them.
void mmLockChannels(mm_word mask)
{
    mmLockChannelsQuick(mask);

    // It stops them, even if they were already locked
    for (int i = 0; i < NUM_CHANNELS; i++)
    {
        if (mask & (1 << i))
            StopActiveChannel(i);
    }
}

// Stop active channel
static void StopActiveChannel(mm_word index)
{
    mm_module_channel *channels;
    mm_word num_channels;

    mm_mixer_channel *mix_ch = &mm_mix_channels[index];

    mix_ch->key_on = 0;
    mix_ch->samp = 0;
    mix_ch->tpan = 0;
    mix_ch->vol = 0;
    mix_ch->cvol = 0;

    // There are more channels than physical sound channels,
    // but there was no check for that in the asm... :/
    if (index < NUM_PHYS_CHANNELS)
        REG_SOUNDXCNT(index) = 0;

    mm_active_channel *act_ch = &mm_achannels[index];
    mm_byte prev_flags = act_ch->flags;
    act_ch->flags = 0;
    act_ch->type = 0;

    if (prev_flags & MCAF_EFFECT)
        return;

    if (prev_flags & MCAF_SUB)
    {
        channels = mm_schannels;
        num_channels = MP_SCHANNELS;
    }
    else
    {
        channels = mm_pchannels;
        num_channels = mm_num_mch;
    }

    // This was 99.9999% bugged, as it did not iterate, but just checked the same index.
    for (mm_word i = 0; i < num_channels; i++)
    {
        if (channels[i].alloc == index)
        {
            channels[i].alloc = NO_CHANNEL_AVAILABLE;
            return;
        }
    }
}

static volatile bool process_mixer = false;

static void mmTimerHandler(void)
{
    // Do any critical handling in the IRQ handler, and any non-critical
    // handling in mmProcessThread().
    mmMixerPre();

    process_mixer = true;
}

int mmProcessThread(void *arg)
{
    (void)arg;

    while (1)
    {
        // This thread wakes up whenever the timer fires or we have received a
        // message and we need to handle it. We don't need to do any mixer
        // processing unless the interrupt has happened due to the interrupt
        // firing.

        if (process_mixer)
        {
            process_mixer = false;

            mmUpdateEffects(); // update sound effects
            mmPulse(); // update module playback
            mmMixerMix(); // update audio
            mmSendUpdateToARM9();
        }

        // Note: If the interrupt happens while we're inside mmProcessComms(),
        // cothread_yield_irq_or_signal() reschedules this thread right away. We
        // don't need to check process_mixer after mmProcessComms().
        mmProcessComms();

        cothread_yield_irq_or_signal(IRQ_TIMER(LIBNDS_DEFAULT_TIMER_MUSIC),
                                     MAXMOD_PROCESS_MESSAGES_ARM7);
    }
}

// Install ARM7 system
void mmInstall(int fifo_channel)
{
    mmInitialize(0);
    mmSetupComms(fifo_channel);

    // Create the thread with high priority so that audio processing happens
    // before anything else. 384 bytes of stack seems to be enough, so allocate
    // a bit more to be safe.
    cothread_create_priority(mmProcessThread, NULL, 512, 100, COTHREAD_DETACHED);
}

// Initialize system
void mmInit7(void)
{
    // Init volumes
    mmSetModuleVolume(BASE_VOLUME);
    mmSetJingleVolume(BASE_VOLUME);
    mmSetEffectsVolume(BASE_VOLUME);

    mmUnlockChannels(ALL_PHYS_CHANNELS_MASK);

    // Setup channel addresses
    mm_achannels = mm_rds_achannels;
    mm_pchannels = mm_rds_pchannels;
    mm_num_mch = NUM_CHANNELS;
    mm_num_ach = NUM_CHANNELS;

    mmSetModuleTempo(BASE_TEMPO);
    mmSetModulePitch(BASE_PITCH);

    mmSetJingleTempo(BASE_TEMPO);
    mmSetJinglePitch(BASE_PITCH);

    mmResetEffects();

    // Setup Mixer
    mmMixerInit();

    // Forward events
    mmSetEventHandler(mmEventForwarder);

    // Mark Maxmod as initialized so that mixing can start
    mmInitialize(1);

    irqSet(IRQ_TIMER(LIBNDS_DEFAULT_TIMER_MUSIC), mmTimerHandler);
    irqEnable(IRQ_TIMER(LIBNDS_DEFAULT_TIMER_MUSIC));
}

// Forward event to arm9
static mm_word mmEventForwarder(mm_word msg, mm_word param)
{
    return mmARM9msg(MSG_ARM7_SONG_EVENT, msg | (param << 8));
}

// Load memory bank address
void mmGetMemoryBank(mm_word n_songs, mm_word n_samples, mm_addr bank)
{
    mmModuleCount = n_songs;
    mmSampleCount = n_samples;

    // In the memory bank the sample bank goes right after the module bank
    mmModuleBank = bank;
    mmSampleBank = bank + (n_songs * sizeof(mm_addr));

    // Initialize system
    mmInit7();
}

mm_word mmGetModuleCount(void)
{
    return mmModuleCount;
}

mm_word mmGetSampleCount(void)
{
    return mmSampleCount;
}

mm_word *mppGetSampleNameList(void)
{
    // The ARM7 doesn't have access to the dictionary
    return NULL;
}

mm_word *mppGetModuleNameList(void)
{
    // The ARM7 doesn't have access to the dictionary
    return NULL;
}

mm_mas_ds_sample *mmGetSampleAddress(mm_word id)
{
    // Get address in RAM of a sample from its ID. It must have been loaded.

    mm_word addr = mmSampleBank[id];
    addr &= 0xFFFFFF; // Mask out counter value

    if (addr == 0)
        return NULL;

    // Turn this into a main RAM address from an offset
    addr += 0x2000000;

    // The pointers in mmSampleBank are pointers to MAS file objects. We
    // need to skip the header of the MAS file to get the pointer to the
    // sample data. Normally there is more data after the header, but a MAS
    // file generated from a WAV file only has the header and a sample.
    addr += sizeof(mm_mas_prefix);

    return (mm_mas_ds_sample *)addr;
}

uintptr_t mmGetModuleAddress(mm_word id)
{
    return (uintptr_t)mmModuleBank[id];
}
