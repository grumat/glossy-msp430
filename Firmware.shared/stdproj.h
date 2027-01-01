#pragma once

#define STDPROJ_H__INCLUDED__

#ifndef __cplusplus
	#error Project requires a C++ compiler
#endif
#if __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
	#error Project requires a little endian MCU
#endif


#include <bmt.h>

//! Firmware version string, reported by the GDB monitor "version" command and
//! the startup banner. Bump on release.
#define GLOSSY_FW_VERSION		"0.2.0-dev"

//#define OPT_IMPLEMENT_TEST_DB

// Project settings should select the correct `platform.h` file path
#include <platform.h>

// SBW transport selection (independent of JTAG; only one of the two is brought
// up at runtime — see "Init() is sovereign" in TIM_SBW_DRIVER.md).
#ifndef OPT_SBW_IMPLEMENTATION
	#define OPT_SBW_IMPLEMENTATION		OPT_SBW_IMPL_OFF
#endif

#if OPT_SBW_IMPLEMENTATION == OPT_SBW_IMPL_TIM
	#define OPT_INCLUDE_SBW_TIM_		1
#endif

#ifndef OPT_INCLUDE_SBW_TIM_
	#define OPT_INCLUDE_SBW_TIM_		0
#endif

static_assert(ValidateBoard<Board, OPT_INCLUDE_SBW_TIM_ != 0>());


/// A stop watch object
using StopWatch = Timer::MicroStopWatch<TickTimer>;

/// USART for the GDB port
using UsartGdbSettings = UsartTemplate<Board::kGdbUsart, SysClk, 115200>;

/// Defines a dual FIFO buffer for GDB UART port
using UsartGdbBuffer = UartFifo<UsartGdbSettings, 256, 64>;
/// The UART driver using interrupts
using UsartGdbDriver = UsartIntDriverModel<UsartGdbBuffer>;
/// Singleton for the GDB UART
extern UsartGdbDriver gUartGdb;

using Trace_ = SwoChannel<0>;
using Error_ = SwoChannel<1>;
#ifdef DEBUG
using Debug_ = SwoChannel<2>;
#else
using Debug_ = SwoDummyChannel;
#endif
using SwoTrace = SwoTraceSetup <SysClk, SwoProtocol::kAsynchronous, Board::kFeatures.swo_Hz, Trace_, Error_, Debug_>;
// A stream object for the trace output
using Trace = OutStream<Trace_>;
using Error = OutStream<Error_>;
using Debug = OutStream<Debug_>;

#ifdef DEBUG
#	define WATCHPOINT()		__NOP()
#else
#	define WATCHPOINT()
#endif
