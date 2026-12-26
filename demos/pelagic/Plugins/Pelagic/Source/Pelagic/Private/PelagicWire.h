// The line to the page around the game: two short lists of numbers in memory both sides can see.
// The page writes In (steering, settings, what is worn). The game writes Out (score, beat, what just happened).
// The page's half is wire.ts, in the web page around the game. Change both.
// MIT Licensed - rarecube
#pragma once

#include "CoreMinimal.h"

namespace Pelagic
{
	enum class EIn : int32
	{
		SteerX, SteerY, Kicks, Mode, Music, Effects, Shake, Hide,
		/** Degrees to look off to one side of the lead, so it is not behind a menu. Below zero, the menu is under it. */
		Aside,
		Assist, Quality, Runs, Calm, Reveals, RevealHide, Sounds, SoundKind,
		/** How many of the pod wear something of the player's, then hide and seed for each */
		Guests, Guest,
		/** Jump to a part of the show: ten for each time it was asked, plus the part from one */
		Part = 47,
		/** Held down: slow time. Counted: call the herd. */
		Slow, Calls, Count = 56
	};
	/** Demo: the show. Swim: a player. Hold: nothing moves. Look: one dolphin, close. Idle: the show without its rings, behind a menu. */
	enum class EMode : int32 { Demo, Swim, Hold, Look, Idle };
	enum class EOut : int32
	{
		Ready, Beat, Mood, Score, Chain, Best, Left, Speed, Height, Pod, Rings, Running, Fps, Scale, Depth, Air,
		/** What is lined up: where on the screen (half its width is 1), what it is, how far */
		LockX, LockY, Lock, LockFar,
		Rush, Health, ChainLeft, Foes, Pace, Rest, Cine,
		/** The next place to find: where on the screen, how far, which */
		GoX, GoY, GoFar, Go,
		Eaten, Beaten, Found, Pearls,
		/** How many things have happened, then the last sixteen: what, and how much */
		News = 46, Item = 48,
		/** What sonar hears: across, ahead (metres), and what. Zero is nothing. */
		Blip = 80, Count = Blip + 28 * 3
	};
	enum class EBlip : int32 { None, Place, New, Fish, Foe, Ring, Pearl };
	/** What can happen. Same order as the page's list. */
	enum class ENews : int32 { None, Ring, Miss, OnBeat, Leap, Flip, Roll, Clean, Flat, Pod, Mood, Over, Surge, Eat, Strike, Beaten, Hurt, Close, Charge, Foes, Place, Lost, Call, Dash, Edge, Pearl };

	class FWire
	{
	public:
		/** Tell the page where the lists are */
		static void Open();
		static float Get(EIn What, int32 More = 0);
		static void Set(EOut What, float Value, int32 More = 0);
		static void Tell(ENews What, float Much = 0);
	};
}
