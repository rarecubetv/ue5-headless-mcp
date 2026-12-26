#include "PelagicWire.h"

#if PLATFORM_WASM
#include <emscripten/em_asm.h>
#endif

namespace Pelagic
{
	// What a page would say. With no page around it the demo plays by itself, so it starts with these.
	// SteerX, SteerY, Kicks, Mode, Music, Effects, Shake, Hide, Aside, Assist, Quality
	static float In[int32(EIn::Count)] = { 0, 0, 0, 0, 0.7f, 0.8f, 1, 0, 0, 0.55f, 2 };
	static float Out[int32(EOut::Count)] = {};

	void FWire::Open()
	{
#if PLATFORM_WASM
		MAIN_THREAD_ASYNC_EM_ASM({
			// (one line each: a comma in here would end the macro)
			var wire = {};
			wire.memory = HEAPU8.buffer;
			wire.input = Number($0);
			wire.output = Number($1);
			Module["pelagic"] = wire;
			window.dispatchEvent(new CustomEvent("pelagic-wire"));
		}, double(UPTRINT(In)), double(UPTRINT(Out)));
#endif
	}

	// Four bytes at a time, so neither side can ever read half a number
	float FWire::Get(EIn What, int32 More)
	{
		return *const_cast<const volatile float*>(&In[int32(What) + More]);
	}
	void FWire::Set(EOut What, float Value, int32 More)
	{
		*const_cast<volatile float*>(&Out[int32(What) + More]) = Value;
	}
	void FWire::Tell(ENews What, float Much)
	{
		const int32 N = int32(Out[int32(EOut::News)]);
		const int32 Slot = int32(EOut::Item) + (N % 16) * 2;
		Out[Slot] = float(What);
		Out[Slot + 1] = Much;
		FPlatformMisc::MemoryBarrier();
		Out[int32(EOut::News)] = float(N + 1);
	}
}
