/*
 * Copyright (C) 2010 The Android Open Source Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

/** \file SDL.c SDL platform implementation */

#include "sles_allinclusive.h"


/** \brief Called by SDL to fill the next audio output buffer */

static void SDLCALL SDL_callback(void *context, SDL_AudioStream *stream,
                                 int additional_amount, int total_amount)
{
    IEngine *thisEngine = (IEngine *) context;
    // A peek lock would be risky if output mixes are dynamic, so we use SDL_PauseAudio to
    // temporarily disable callbacks during any change to the current output mix, and use a
    // shared lock here
    interface_lock_shared(thisEngine);
    COutputMix *outputMix = thisEngine->mOutputMix;
    interface_unlock_shared(thisEngine);
    if (NULL != outputMix) {
        SLOutputMixExtItf OutputMixExt = &outputMix->mOutputMixExt.mItf;
        Uint8 *buffer = (Uint8 *)SDL_malloc((size_t)additional_amount);
        if (buffer != NULL) {
            IOutputMixExt_FillBuffer(OutputMixExt, buffer, (SLuint32) additional_amount);
            SDL_PutAudioStreamData(stream, buffer, additional_amount);
            SDL_free(buffer);
        }
    }
}


/** \brief Called during slCreateEngine to initialize SDL */

void SDL_open(IEngine *thisEngine)
{
    SDL_AudioSpec fmt;
	char *freq_override = getenv("SLES_SDL_FREQ");
	if(freq_override) {
		int freq = atoi(freq_override);
		SL_LOGI("SLES_SDL_FREQ provided; using sample frequency of %d kHz\n", freq);
	    fmt.freq = freq;
	}
	else {
	    fmt.freq = 44100;
	}
    fmt.format = SDL_AUDIO_S16;
    fmt.channels = STEREO_CHANNELS;

    SDL_InitSubSystem(SDL_INIT_AUDIO);

    thisEngine->mAudioStream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,
        &fmt, SDL_callback, thisEngine);

    if (thisEngine->mAudioStream == NULL) {
        SL_LOGE("Unable to open audio: %s", SDL_GetError());
        exit(EXIT_FAILURE);
    }
}


/** \brief Called during Object::Destroy for engine to shutdown SDL */

void SDL_close(IEngine *thisEngine)
{
    if (thisEngine->mAudioStream != NULL) {
        SDL_DestroyAudioStream(thisEngine->mAudioStream);
        thisEngine->mAudioStream = NULL;
    }
}
