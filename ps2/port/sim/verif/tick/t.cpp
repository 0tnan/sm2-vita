#include <cstdint>
#include <cstring>
#include <cassert>
#include <algorithm>
#include <cstdlib>
#include <cstdio>
typedef uint32_t uint32; typedef uint16_t uint16; typedef int32_t int32; typedef uint64_t uint64; typedef uint8_t uint8;
#undef assert
#define assert(x) do { if(!(x)) { printf("assert %s\n",#x); exit(1);} } while(0)
#define override
struct CLog { static CLog& GetInstance(){static CLog l;return l;} void Print(...){} void Warn(...){} };
namespace PS2 { enum { EE_CLOCK_FREQ=294912000, GS_NTSC_HSYNC_FREQ=15734, GPU_DOT_CLOCK_FREQ=13500000 }; }
struct CGSHandler { uint32 f=15625; uint32 GetCrtHSyncFrequency() const { return f; } };
struct CINTC { enum { INTC_LINE_TIMER0=9 }; uint64 n=0; uint32 seen=0; void AssertLine(uint32 l){ seen|=1u<<l; n=n*31+l; } };
namespace Old {



class CTimer
{
public:
	enum
	{
		MODE_CLOCK_SELECT = 0x003,

		MODE_CLOCK_SELECT_BUSCLOCK = 0x000,
		MODE_CLOCK_SELECT_BUSCLOCK16 = 0x001,
		MODE_CLOCK_SELECT_BUSCLOCK256 = 0x002,
		MODE_CLOCK_SELECT_EXTERNAL = 0x003,

		MODE_GATE_ENABLE = 0x004,

		MODE_GATE_SELECT = 0x008,
		MODE_GATE_SELECT_HBLANK = 0x000,
		MODE_GATE_SELECT_VBLANK = 0x008,

		MODE_GATE_MODE = 0x030,
		MODE_GATE_MODE_COUNTLOW = 0x000,
		MODE_GATE_MODE_HIGHEDGE = 0x010,
		MODE_GATE_MODE_LOWEDGE = 0x020,
		MODE_GATE_MODE_BOTHEDGE = 0x030,

		MODE_ZERO_RETURN = 0x040,
		MODE_COUNT_ENABLE = 0x080,
		MODE_EQUAL_INT_ENABLE = 0x100,
		MODE_OVERFLOW_INT_ENABLE = 0x200,
		MODE_EQUAL_FLAG = 0x400,
		MODE_OVERFLOW_FLAG = 0x800,
	};

	enum REGISTER
	{
		T1_COUNT = 0x10000800,

		T2_MODE = 0x10001010,

		T3_COUNT = 0x10001800,
		T3_MODE = 0x10001810,
		T3_COMP = 0x10001820,
	};

	CTimer(CINTC&, CGSHandler*&);
	virtual ~CTimer() = default;

	void Reset();

	void Count(unsigned int);

	uint32 GetRegister(uint32);
	void SetRegister(uint32, uint32);


	void NotifyVBlankStart();
	void NotifyVBlankEnd();

private:
	enum
	{
		MAX_TIMER = 4,
	};

	void DisassembleGet(uint32);
	void DisassembleSet(uint32, uint32);

	void ProcessGateEdgeChange(uint32, uint32);

	struct TIMER
	{
		uint32 nCOUNT;
		uint32 nMODE;
		uint32 nCOMP;
		uint32 nHOLD;

		uint32 clockRemain;
	};

	TIMER m_timer[MAX_TIMER];
	CINTC& m_intc;
	CGSHandler*& m_gs;
};


#define LOG_NAME ("ee_timer")

#define STATE_REGS_XML ("timer/regs.xml")

CTimer::CTimer(CINTC& intc, CGSHandler*& gs)
    : m_intc(intc)
    , m_gs(gs)
{
	Reset();
}

void CTimer::Reset()
{
	memset(m_timer, 0, sizeof(TIMER) * 4);
}

void CTimer::Count(unsigned int ticks)
{
	for(unsigned int i = 0; i < MAX_TIMER; i++)
	{
		auto& timer = m_timer[i];

		if(!(timer.nMODE & MODE_COUNT_ENABLE)) continue;

		uint32 previousCount = timer.nCOUNT;
		uint32 nextCount = timer.nCOUNT;

		uint32 divider = 1;
		//BUSCLOCK runs at half EE frequency
		switch(timer.nMODE & MODE_CLOCK_SELECT)
		{
		case MODE_CLOCK_SELECT_BUSCLOCK:
			divider = 1 * 2;
			break;
		case MODE_CLOCK_SELECT_BUSCLOCK16:
			divider = 16 * 2;
			break;
		case MODE_CLOCK_SELECT_BUSCLOCK256:
			divider = 256 * 2;
			break;
		case MODE_CLOCK_SELECT_EXTERNAL:
		{
			assert(m_gs);
			uint32 hSyncFreq = m_gs->GetCrtHSyncFrequency();
			static uint32 lastFreq = 0, lastDivider = 1;
			if(hSyncFreq != lastFreq)
			{
				lastFreq = hSyncFreq;
				lastDivider = PS2::EE_CLOCK_FREQ / hSyncFreq;
			}
			divider = lastDivider;
		}
		break;
		}

		//Compute increment
		uint32 totalTicks = timer.clockRemain + ticks;
		uint32 countAdd = 0;
		if((divider & (divider - 1)) == 0)
		{
			countAdd = totalTicks >> __builtin_ctz(divider);
		}
		else if(totalTicks >= divider)
		{
			countAdd = totalTicks / divider;
		}
		timer.clockRemain = totalTicks - (countAdd * divider);
		nextCount = previousCount + countAdd;

		uint32 compare = (timer.nCOMP == 0) ? 0x10000 : timer.nCOMP;
		uint32 newFlags = 0;

		//Check if it hit the reference value
		if((previousCount < compare) && (nextCount >= compare))
		{
			newFlags |= MODE_EQUAL_FLAG;
			if(timer.nMODE & MODE_ZERO_RETURN)
			{
				timer.nCOUNT = nextCount - compare;
			}
			else
			{
				timer.nCOUNT = nextCount;
			}
		}
		else
		{
			timer.nCOUNT = nextCount;
		}

		if(timer.nCOUNT >= 0x10000)
		{
			newFlags |= MODE_OVERFLOW_FLAG;
			timer.nCOUNT &= 0xFFFF;
		}
		timer.nMODE |= newFlags;

		uint32 nMask = (timer.nMODE & 0x300) << 2;
		bool interruptPending = (newFlags & nMask) != 0;
		if(interruptPending)
		{
			m_intc.AssertLine(CINTC::INTC_LINE_TIMER0 + i);
		}
	}
}

uint32 CTimer::GetRegister(uint32 nAddress)
{
	DisassembleGet(nAddress);

	unsigned int nTimerId = (nAddress >> 11) & 0x3;

	switch(nAddress & 0x7FF)
	{
	case 0x00:
		return m_timer[nTimerId].nCOUNT & 0xFFFF;
		break;
	case 0x04:
	case 0x08:
	case 0x0C:
		break;

	case 0x10:
		return m_timer[nTimerId].nMODE;
		break;
	case 0x14:
	case 0x18:
	case 0x1C:
		break;

	case 0x20:
		return m_timer[nTimerId].nCOMP;
		break;
	case 0x24:
	case 0x28:
	case 0x2C:
		break;

	case 0x30:
		return m_timer[nTimerId].nHOLD;
		break;
	case 0x34:
	case 0x38:
	case 0x3C:
		break;

	default:
		CLog::GetInstance().Warn(LOG_NAME, "Read an unhandled IO port (0x%08X).\r\n", nAddress);
		break;
	}

	return 0;
}

void CTimer::SetRegister(uint32 nAddress, uint32 nValue)
{
	DisassembleSet(nAddress, nValue);

	unsigned int nTimerId = (nAddress >> 11) & 0x3;

	switch(nAddress & 0x7FF)
	{
	case 0x00:
		m_timer[nTimerId].nCOUNT = nValue & 0xFFFF;
		break;
	case 0x04:
	case 0x08:
	case 0x0C:
		break;

	case 0x10:
		m_timer[nTimerId].nMODE &= ~(nValue & 0xC00);
		m_timer[nTimerId].nMODE &= 0xC00;
		m_timer[nTimerId].nMODE |= nValue & ~0xC00;
		break;
	case 0x14:
	case 0x18:
	case 0x1C:
		break;

	case 0x20:
		m_timer[nTimerId].nCOMP = nValue & 0xFFFF;
		break;
	case 0x24:
	case 0x28:
	case 0x2C:
		break;

	case 0x30:
		m_timer[nTimerId].nHOLD = nValue & 0xFFFF;
		break;
	case 0x34:
	case 0x38:
	case 0x3C:
		break;

	default:
		CLog::GetInstance().Warn(LOG_NAME, "Wrote to an unhandled IO port (0x%08X, 0x%08X).\r\n", nAddress, nValue);
		break;
	}
}

void CTimer::DisassembleGet(uint32 nAddress)
{
	unsigned int nTimerId = (nAddress >> 11) & 0x3;

	switch(nAddress & 0x7FF)
	{
	case 0x00:
		CLog::GetInstance().Print(LOG_NAME, "= T%i_COUNT\r\n", nTimerId);
		break;

	case 0x10:
		CLog::GetInstance().Print(LOG_NAME, "= T%i_MODE\r\n", nTimerId);
		break;

	case 0x20:
		CLog::GetInstance().Print(LOG_NAME, "= T%i_COMP\r\n", nTimerId);
		break;

	case 0x30:
		CLog::GetInstance().Print(LOG_NAME, "= T%i_HOLD\r\n", nTimerId);
		break;
	}
}

void CTimer::DisassembleSet(uint32 nAddress, uint32 nValue)
{
	unsigned int nTimerId = (nAddress >> 11) & 0x3;

	switch(nAddress & 0x7FF)
	{
	case 0x00:
		CLog::GetInstance().Print(LOG_NAME, "T%i_COUNT = 0x%08X\r\n", nTimerId, nValue);
		break;

	case 0x10:
		CLog::GetInstance().Print(LOG_NAME, "T%i_MODE = 0x%08X\r\n", nTimerId, nValue);
		break;

	case 0x20:
		CLog::GetInstance().Print(LOG_NAME, "T%i_COMP = 0x%08X\r\n", nTimerId, nValue);
		break;

	case 0x30:
		CLog::GetInstance().Print(LOG_NAME, "T%i_HOLD = 0x%08X\r\n", nTimerId, nValue);
		break;
	}
}



void CTimer::NotifyVBlankStart()
{
	ProcessGateEdgeChange(MODE_GATE_SELECT_VBLANK, MODE_GATE_MODE_HIGHEDGE);
}

void CTimer::NotifyVBlankEnd()
{
	ProcessGateEdgeChange(MODE_GATE_SELECT_VBLANK, MODE_GATE_MODE_LOWEDGE);
}

void CTimer::ProcessGateEdgeChange(uint32 gate, uint32 edgeMode)
{
	for(unsigned int i = 0; i < MAX_TIMER; i++)
	{
		auto& timer = m_timer[i];
		if(!(timer.nMODE & MODE_COUNT_ENABLE)) continue;
		if(!(timer.nMODE & MODE_GATE_ENABLE)) continue;

		if((timer.nMODE & MODE_GATE_SELECT) != gate) continue;

		uint32 gateMode = (timer.nMODE & MODE_GATE_MODE);
		if((edgeMode & gateMode) == edgeMode)
		{
			timer.nCOUNT = 0;
			timer.clockRemain = 0;
		}
	}
}

#undef LOG_NAME
#undef STATE_REGS_XML
}
namespace Old { template<class T> struct convertible { T v() const { T r; memcpy(&r,this,sizeof r); return r; } operator T() const { return v(); } void operator<<=(T x) { memcpy(this,&x,sizeof x); } }; }
namespace Old { namespace Iop { struct CIntc { enum { LINE_RTC0=4,LINE_RTC1=5,LINE_RTC2=6,LINE_RTC3=14,LINE_RTC4=15,LINE_RTC5=16 }; uint32 seen=0; void AssertLine(uint32 l){ seen|=1u<<l; } };



	class CIntc;

	class CRootCounters
	{
	public:
		struct MODE : public convertible<uint32>
		{
			unsigned int en : 1;
			unsigned int unused0 : 2;
			unsigned int tar : 1;
			unsigned int iq1 : 1;
			unsigned int unused1 : 1;
			unsigned int iq2 : 1;
			unsigned int unused2 : 1;
			unsigned int clc : 1;
			unsigned int div : 2; //Assuming it's two bits here, but not sure about that
			unsigned int unused3 : 21;
		};
		static_assert(sizeof(MODE) == sizeof(uint32), "MODE structure size is too small");

		CRootCounters(unsigned int, Iop::CIntc&);
		virtual ~CRootCounters() = default;

		void Reset();


		void Update(unsigned int);

		uint32 ReadRegister(uint32);
		uint32 WriteRegister(uint32, uint32);

		enum
		{
			ADDR_BEGIN1 = 0x1F801100,
			ADDR_END1 = 0x1F80112F,

			ADDR_BEGIN2 = 0x1F801480,
			ADDR_END2 = 0x1F8014AF,
		};

		enum
		{
			CNT0_BASE = 0x1F801100,
			CNT1_BASE = 0x1F801110,
			CNT2_BASE = 0x1F801120,

			CNT3_BASE = 0x1F801480,
			CNT4_BASE = 0x1F801490,
			CNT5_BASE = 0x1F8014A0,
		};

		enum
		{
			CNT_COUNT = 0,
			CNT_MODE = 4,
			CNT_TARGET = 8,
		};

		enum
		{
			MAX_COUNTERS = 6,
		};

		enum COUNTER_SOURCE
		{
			COUNTER_SOURCE_SYSCLOCK = 1,
			COUNTER_SOURCE_PIXEL = 2,
			COUNTER_SOURCE_HLINE = 4,
			COUNTER_SOURCE_HOLD = 8
		};

		enum COUNTER_SCALE
		{
			COUNTER_SCALE_1 = 0,
			COUNTER_SCALE_8 = 1,
			COUNTER_SCALE_16 = 2,
			COUNTER_SCALE_256 = 3
		};

		static const uint32 g_counterInterruptLines[MAX_COUNTERS];
		static const uint32 g_counterBaseAddresses[MAX_COUNTERS];
		static const uint32 g_counterSources[MAX_COUNTERS];
		static const uint32 g_counterSizes[MAX_COUNTERS];
		static const uint32 g_counterMaxScales[MAX_COUNTERS];

	private:
		struct COUNTER
		{
			uint32 count;
			MODE mode;
			uint32 target;
			uint32 clockRemain;
		};

		void DisassembleRead(uint32);
		void DisassembleWrite(uint32, uint32);

		static unsigned int GetCounterIdByAddress(uint32);

		COUNTER m_counter[MAX_COUNTERS];
		unsigned int m_hsyncClocks;
		unsigned int m_pixelClocks;
		Iop::CIntc& m_intc;
	};


#define LOG_NAME ("iop_counters")

#define STATE_REGS_XML ("iop_counters/regs.xml")



// clang-format off
const uint32 CRootCounters::g_counterInterruptLines[MAX_COUNTERS] =
{
	CIntc::LINE_RTC0,
	CIntc::LINE_RTC1,
	CIntc::LINE_RTC2,
	CIntc::LINE_RTC3,
	CIntc::LINE_RTC4,
	CIntc::LINE_RTC5
};

const uint32 CRootCounters::g_counterBaseAddresses[MAX_COUNTERS] =
{
	CNT0_BASE,
	CNT1_BASE,
	CNT2_BASE,
	CNT3_BASE,
	CNT4_BASE,
	CNT5_BASE
};

const uint32 CRootCounters::g_counterSources[MAX_COUNTERS] =
{
	COUNTER_SOURCE_SYSCLOCK | COUNTER_SOURCE_PIXEL | COUNTER_SOURCE_HOLD,
	COUNTER_SOURCE_SYSCLOCK | COUNTER_SOURCE_HLINE | COUNTER_SOURCE_HOLD,
	COUNTER_SOURCE_SYSCLOCK,
	COUNTER_SOURCE_SYSCLOCK | COUNTER_SOURCE_HLINE,
	COUNTER_SOURCE_SYSCLOCK,
	COUNTER_SOURCE_SYSCLOCK
};

const uint32 CRootCounters::g_counterSizes[MAX_COUNTERS] =
{
	16,
	16,
	16,
	32,
	32,
	32
};

const uint32 CRootCounters::g_counterMaxScales[MAX_COUNTERS] =
{
	1,
	1,
	8,
	1,
	256,
	256
};
// clang-format on

CRootCounters::CRootCounters(unsigned int clockFreq, CIntc& intc)
    : m_hsyncClocks(clockFreq / PS2::GS_NTSC_HSYNC_FREQ)
    , m_pixelClocks(clockFreq / PS2::GPU_DOT_CLOCK_FREQ)
    , m_intc(intc)
{
	Reset();
}

unsigned int CRootCounters::GetCounterIdByAddress(uint32 address)
{
	return (address >= ADDR_BEGIN2) ? ((address - CNT3_BASE) / 0x10) + 3 : ((address - CNT0_BASE) / 0x10);
}

void CRootCounters::Reset()
{
	memset(&m_counter, 0, sizeof(m_counter));
}



void CRootCounters::Update(unsigned int ticks)
{
	for(unsigned int i = 0; i < MAX_COUNTERS; i++)
	{
		auto& counter = m_counter[i];
		if(i == 2 && counter.mode.en) continue;
		//Compute count increment
		uint32 clockRatio = 1;
		if(i == 0 && counter.mode.clc)
		{
			clockRatio = m_pixelClocks;
		}
		if(((i == 1) || (i == 3)) && counter.mode.clc)
		{
			clockRatio = m_hsyncClocks;
		}
		if(i == 2 && (counter.mode.div != COUNTER_SCALE_1))
		{
			assert(counter.mode.div == COUNTER_SCALE_8);
			clockRatio = 8;
		}
		if(
		    ((i == 4) || (i == 5)) &&
		    (counter.mode.div != COUNTER_SCALE_1))
		{
			switch(counter.mode.div)
			{
			case COUNTER_SCALE_8:
				clockRatio = 8;
				break;
			case COUNTER_SCALE_16:
				clockRatio = 16;
				break;
			case COUNTER_SCALE_256:
				clockRatio = 256;
				break;
			}
		}
		uint32 totalTicks = counter.clockRemain + ticks;
		uint64 countAdd = totalTicks;
		if(clockRatio == 1)
		{
			counter.clockRemain = 0;
		}
		else
		{
			countAdd = totalTicks / clockRatio;
			counter.clockRemain = totalTicks % clockRatio;
		}
		//Update count
		uint64 counterMax = 0;
		if(g_counterSizes[i] == 16)
		{
			counterMax = counter.mode.tar ? static_cast<uint16>(counter.target) : 0xFFFF;
		}
		else
		{
			counterMax = counter.mode.tar ? counter.target : 0xFFFFFFFF;
		}
		uint64 counterTemp = static_cast<uint64>(counter.count) + countAdd;
		if(counterTemp >= counterMax)
		{
			counterTemp -= counterMax;
			if(counter.mode.iq1 && counter.mode.iq2)
			{
				m_intc.AssertLine(g_counterInterruptLines[i]);
			}
		}
		if(g_counterSizes[i] == 16)
		{
			counter.count = static_cast<uint16>(counterTemp);
		}
		else
		{
			counter.count = static_cast<uint32>(counterTemp);
		}
	}
}

uint32 CRootCounters::ReadRegister(uint32 address)
{
#ifdef _DEBUG
	DisassembleRead(address);
#endif
	unsigned int counterId = GetCounterIdByAddress(address);
	unsigned int registerId = address & 0x0F;
	assert(counterId < MAX_COUNTERS);
	switch(registerId)
	{
	case CNT_COUNT:
		return m_counter[counterId].count;
		break;
	case CNT_MODE:
		return m_counter[counterId].mode;
		break;
	case CNT_TARGET:
		return m_counter[counterId].target;
		break;
	}
	return 0;
}

uint32 CRootCounters::WriteRegister(uint32 address, uint32 value)
{
#ifdef _DEBUG
	DisassembleWrite(address, value);
#endif
	unsigned int counterId = GetCounterIdByAddress(address);
	unsigned int registerId = address & 0x0F;
	assert(counterId < MAX_COUNTERS);
	COUNTER& counter = m_counter[counterId];
	switch(registerId)
	{
	case CNT_COUNT:
		counter.count = value;
		break;
	case CNT_MODE:
		counter.mode <<= value;
		break;
	case CNT_TARGET:
		counter.target = value;
		break;
	}
	return 0;
}

void CRootCounters::DisassembleRead(uint32 address)
{
	unsigned int counterId = GetCounterIdByAddress(address);
	unsigned int registerId = address & 0x0F;
	switch(registerId)
	{
	case CNT_COUNT:
		CLog::GetInstance().Print(LOG_NAME, "CNT%d: = COUNT\r\n", counterId);
		break;
	case CNT_MODE:
		CLog::GetInstance().Print(LOG_NAME, "CNT%d: = MODE\r\n", counterId);
		break;
	case CNT_TARGET:
		CLog::GetInstance().Print(LOG_NAME, "CNT%d: = TARGET\r\n", counterId);
		break;
	default:
		CLog::GetInstance().Print(LOG_NAME, "Reading an unknown register (0x%08X).\r\n", address);
		break;
	}
}

void CRootCounters::DisassembleWrite(uint32 address, uint32 value)
{
	unsigned int counterId = GetCounterIdByAddress(address);
	unsigned int registerId = address & 0x0F;
	switch(registerId)
	{
	case CNT_COUNT:
		CLog::GetInstance().Print(LOG_NAME, "CNT%d: COUNT = 0x%04X\r\n", counterId, value);
		break;
	case CNT_MODE:
		CLog::GetInstance().Print(LOG_NAME, "CNT%d: MODE = 0x%08X\r\n", counterId, value);
		break;
	case CNT_TARGET:
		CLog::GetInstance().Print(LOG_NAME, "CNT%d: TARGET = 0x%04X\r\n", counterId, value);
		break;
	default:
		CLog::GetInstance().Print(LOG_NAME, "Writing to an unknown register (0x%08X, 0x%08X).\r\n", address, value);
		break;
	}
}

#undef LOG_NAME
#undef STATE_REGS_XML
} }
namespace New {



class CTimer
{
public:
	enum
	{
		MODE_CLOCK_SELECT = 0x003,

		MODE_CLOCK_SELECT_BUSCLOCK = 0x000,
		MODE_CLOCK_SELECT_BUSCLOCK16 = 0x001,
		MODE_CLOCK_SELECT_BUSCLOCK256 = 0x002,
		MODE_CLOCK_SELECT_EXTERNAL = 0x003,

		MODE_GATE_ENABLE = 0x004,

		MODE_GATE_SELECT = 0x008,
		MODE_GATE_SELECT_HBLANK = 0x000,
		MODE_GATE_SELECT_VBLANK = 0x008,

		MODE_GATE_MODE = 0x030,
		MODE_GATE_MODE_COUNTLOW = 0x000,
		MODE_GATE_MODE_HIGHEDGE = 0x010,
		MODE_GATE_MODE_LOWEDGE = 0x020,
		MODE_GATE_MODE_BOTHEDGE = 0x030,

		MODE_ZERO_RETURN = 0x040,
		MODE_COUNT_ENABLE = 0x080,
		MODE_EQUAL_INT_ENABLE = 0x100,
		MODE_OVERFLOW_INT_ENABLE = 0x200,
		MODE_EQUAL_FLAG = 0x400,
		MODE_OVERFLOW_FLAG = 0x800,
	};

	enum REGISTER
	{
		T1_COUNT = 0x10000800,

		T2_MODE = 0x10001010,

		T3_COUNT = 0x10001800,
		T3_MODE = 0x10001810,
		T3_COMP = 0x10001820,
	};

	CTimer(CINTC&, CGSHandler*&);
	virtual ~CTimer() = default;

	void Reset();

	void Count(unsigned int);

	uint32 GetRegister(uint32);
	void SetRegister(uint32, uint32);


	void NotifyVBlankStart();
	void NotifyVBlankEnd();

private:
	enum
	{
		MAX_TIMER = 4,
	};

	void DisassembleGet(uint32);
	void DisassembleSet(uint32, uint32);

	void ProcessGateEdgeChange(uint32, uint32);

	//Ticks are kept aside until one of them can change something else than a count
	void Step(unsigned int);
	void Settle();
	void Plan();
	uint32 GetDivider(uint32);

	struct TIMER
	{
		uint32 nCOUNT;
		uint32 nMODE;
		uint32 nCOMP;
		uint32 nHOLD;

		uint32 clockRemain;
	};

	TIMER m_timer[MAX_TIMER];
	uint32 m_dividers[MAX_TIMER] = {}; //0: does not count
	uint32 m_late = 0, m_horizon = 0;
	uint32 m_externalFreq = 0; //0: no timer uses it
	CINTC& m_intc;
	CGSHandler*& m_gs;
};


#define LOG_NAME ("ee_timer")

#define STATE_REGS_XML ("timer/regs.xml")

CTimer::CTimer(CINTC& intc, CGSHandler*& gs)
    : m_intc(intc)
    , m_gs(gs)
{
	Reset();
}

void CTimer::Reset()
{
	memset(m_timer, 0, sizeof(TIMER) * 4);
	m_late = m_horizon = 0;
}

uint32 CTimer::GetDivider(uint32 mode)
{
	//BUSCLOCK runs at half EE frequency
	switch(mode & MODE_CLOCK_SELECT)
	{
	default:
	case MODE_CLOCK_SELECT_BUSCLOCK:
		return 1 * 2;
	case MODE_CLOCK_SELECT_BUSCLOCK16:
		return 16 * 2;
	case MODE_CLOCK_SELECT_BUSCLOCK256:
		return 256 * 2;
	case MODE_CLOCK_SELECT_EXTERNAL:
		return PS2::EE_CLOCK_FREQ / m_gs->GetCrtHSyncFrequency();
	}
}

//Exactly what as many calls of Step would do, but for most of them nothing is to be done: they only move the counts, and
//these are worked out when somebody looks, or when the next step reaches a compare value or the end of a count
void CTimer::Count(unsigned int ticks)
{
	if(m_externalFreq && (m_gs->GetCrtHSyncFrequency() != m_externalFreq)) m_horizon = 0;
	m_late += ticks;
	if(m_late < m_horizon) return;
	m_late -= ticks;
	Settle();
	Step(ticks);
	Plan();
}

void CTimer::Settle()
{
	if(m_late == 0) return;
	for(unsigned int i = 0; i < MAX_TIMER; i++)
	{
		if(m_dividers[i] == 0) continue;
		auto& timer = m_timer[i];
		uint32 totalTicks = timer.clockRemain + m_late;
		uint32 countAdd = totalTicks / m_dividers[i];
		timer.clockRemain = totalTicks - (countAdd * m_dividers[i]);
		timer.nCOUNT += countAdd;
	}
	m_horizon = (m_horizon > m_late) ? m_horizon - m_late : 0;
	m_late = 0;
}

//After a change of the registers. Nothing may be kept aside
void CTimer::Plan()
{
	assert(m_late == 0);
	uint64 horizon = 0x40000000;
	m_externalFreq = 0;
	for(unsigned int i = 0; i < MAX_TIMER; i++)
	{
		auto& timer = m_timer[i];
		m_dividers[i] = 0;
		if(!(timer.nMODE & MODE_COUNT_ENABLE)) continue;
		m_dividers[i] = GetDivider(timer.nMODE);
		if((timer.nMODE & MODE_CLOCK_SELECT) == MODE_CLOCK_SELECT_EXTERNAL) m_externalFreq = m_gs->GetCrtHSyncFrequency();
		uint32 compare = (timer.nCOMP == 0) ? 0x10000 : timer.nCOMP;
		uint32 next = (timer.nCOUNT < compare) ? compare : 0x10000;
		uint64 left = static_cast<uint64>(next - timer.nCOUNT) * m_dividers[i];
		horizon = std::min<uint64>(horizon, (left > timer.clockRemain) ? left - timer.clockRemain : 0);
	}
	m_horizon = static_cast<uint32>(horizon);
}

void CTimer::Step(unsigned int ticks)
{
	for(unsigned int i = 0; i < MAX_TIMER; i++)
	{
		auto& timer = m_timer[i];

		if(!(timer.nMODE & MODE_COUNT_ENABLE)) continue;

		uint32 previousCount = timer.nCOUNT;
		uint32 nextCount = timer.nCOUNT;

		uint32 divider = 1;
		//BUSCLOCK runs at half EE frequency
		switch(timer.nMODE & MODE_CLOCK_SELECT)
		{
		case MODE_CLOCK_SELECT_BUSCLOCK:
			divider = 1 * 2;
			break;
		case MODE_CLOCK_SELECT_BUSCLOCK16:
			divider = 16 * 2;
			break;
		case MODE_CLOCK_SELECT_BUSCLOCK256:
			divider = 256 * 2;
			break;
		case MODE_CLOCK_SELECT_EXTERNAL:
		{
			assert(m_gs);
			uint32 hSyncFreq = m_gs->GetCrtHSyncFrequency();
			static uint32 lastFreq = 0, lastDivider = 1;
			if(hSyncFreq != lastFreq)
			{
				lastFreq = hSyncFreq;
				lastDivider = PS2::EE_CLOCK_FREQ / hSyncFreq;
			}
			divider = lastDivider;
		}
		break;
		}

		//Compute increment
		uint32 totalTicks = timer.clockRemain + ticks;
		uint32 countAdd = 0;
		if((divider & (divider - 1)) == 0)
		{
			countAdd = totalTicks >> __builtin_ctz(divider);
		}
		else if(totalTicks >= divider)
		{
			countAdd = totalTicks / divider;
		}
		timer.clockRemain = totalTicks - (countAdd * divider);
		nextCount = previousCount + countAdd;

		uint32 compare = (timer.nCOMP == 0) ? 0x10000 : timer.nCOMP;
		uint32 newFlags = 0;

		//Check if it hit the reference value
		if((previousCount < compare) && (nextCount >= compare))
		{
			newFlags |= MODE_EQUAL_FLAG;
			if(timer.nMODE & MODE_ZERO_RETURN)
			{
				timer.nCOUNT = nextCount - compare;
			}
			else
			{
				timer.nCOUNT = nextCount;
			}
		}
		else
		{
			timer.nCOUNT = nextCount;
		}

		if(timer.nCOUNT >= 0x10000)
		{
			newFlags |= MODE_OVERFLOW_FLAG;
			timer.nCOUNT &= 0xFFFF;
		}
		timer.nMODE |= newFlags;

		uint32 nMask = (timer.nMODE & 0x300) << 2;
		bool interruptPending = (newFlags & nMask) != 0;
		if(interruptPending)
		{
			m_intc.AssertLine(CINTC::INTC_LINE_TIMER0 + i);
		}
	}
}

uint32 CTimer::GetRegister(uint32 nAddress)
{
	DisassembleGet(nAddress);
	Settle();

	unsigned int nTimerId = (nAddress >> 11) & 0x3;

	switch(nAddress & 0x7FF)
	{
	case 0x00:
		return m_timer[nTimerId].nCOUNT & 0xFFFF;
		break;
	case 0x04:
	case 0x08:
	case 0x0C:
		break;

	case 0x10:
		return m_timer[nTimerId].nMODE;
		break;
	case 0x14:
	case 0x18:
	case 0x1C:
		break;

	case 0x20:
		return m_timer[nTimerId].nCOMP;
		break;
	case 0x24:
	case 0x28:
	case 0x2C:
		break;

	case 0x30:
		return m_timer[nTimerId].nHOLD;
		break;
	case 0x34:
	case 0x38:
	case 0x3C:
		break;

	default:
		CLog::GetInstance().Warn(LOG_NAME, "Read an unhandled IO port (0x%08X).\r\n", nAddress);
		break;
	}

	return 0;
}

void CTimer::SetRegister(uint32 nAddress, uint32 nValue)
{
	DisassembleSet(nAddress, nValue);
	Settle();
	m_horizon = 0; //to plan again

	unsigned int nTimerId = (nAddress >> 11) & 0x3;

	switch(nAddress & 0x7FF)
	{
	case 0x00:
		m_timer[nTimerId].nCOUNT = nValue & 0xFFFF;
		break;
	case 0x04:
	case 0x08:
	case 0x0C:
		break;

	case 0x10:
		m_timer[nTimerId].nMODE &= ~(nValue & 0xC00);
		m_timer[nTimerId].nMODE &= 0xC00;
		m_timer[nTimerId].nMODE |= nValue & ~0xC00;
		break;
	case 0x14:
	case 0x18:
	case 0x1C:
		break;

	case 0x20:
		m_timer[nTimerId].nCOMP = nValue & 0xFFFF;
		break;
	case 0x24:
	case 0x28:
	case 0x2C:
		break;

	case 0x30:
		m_timer[nTimerId].nHOLD = nValue & 0xFFFF;
		break;
	case 0x34:
	case 0x38:
	case 0x3C:
		break;

	default:
		CLog::GetInstance().Warn(LOG_NAME, "Wrote to an unhandled IO port (0x%08X, 0x%08X).\r\n", nAddress, nValue);
		break;
	}
}

void CTimer::DisassembleGet(uint32 nAddress)
{
	unsigned int nTimerId = (nAddress >> 11) & 0x3;

	switch(nAddress & 0x7FF)
	{
	case 0x00:
		CLog::GetInstance().Print(LOG_NAME, "= T%i_COUNT\r\n", nTimerId);
		break;

	case 0x10:
		CLog::GetInstance().Print(LOG_NAME, "= T%i_MODE\r\n", nTimerId);
		break;

	case 0x20:
		CLog::GetInstance().Print(LOG_NAME, "= T%i_COMP\r\n", nTimerId);
		break;

	case 0x30:
		CLog::GetInstance().Print(LOG_NAME, "= T%i_HOLD\r\n", nTimerId);
		break;
	}
}

void CTimer::DisassembleSet(uint32 nAddress, uint32 nValue)
{
	unsigned int nTimerId = (nAddress >> 11) & 0x3;

	switch(nAddress & 0x7FF)
	{
	case 0x00:
		CLog::GetInstance().Print(LOG_NAME, "T%i_COUNT = 0x%08X\r\n", nTimerId, nValue);
		break;

	case 0x10:
		CLog::GetInstance().Print(LOG_NAME, "T%i_MODE = 0x%08X\r\n", nTimerId, nValue);
		break;

	case 0x20:
		CLog::GetInstance().Print(LOG_NAME, "T%i_COMP = 0x%08X\r\n", nTimerId, nValue);
		break;

	case 0x30:
		CLog::GetInstance().Print(LOG_NAME, "T%i_HOLD = 0x%08X\r\n", nTimerId, nValue);
		break;
	}
}



void CTimer::NotifyVBlankStart()
{
	ProcessGateEdgeChange(MODE_GATE_SELECT_VBLANK, MODE_GATE_MODE_HIGHEDGE);
}

void CTimer::NotifyVBlankEnd()
{
	ProcessGateEdgeChange(MODE_GATE_SELECT_VBLANK, MODE_GATE_MODE_LOWEDGE);
}

void CTimer::ProcessGateEdgeChange(uint32 gate, uint32 edgeMode)
{
	Settle();
	m_horizon = 0;
	for(unsigned int i = 0; i < MAX_TIMER; i++)
	{
		auto& timer = m_timer[i];
		if(!(timer.nMODE & MODE_COUNT_ENABLE)) continue;
		if(!(timer.nMODE & MODE_GATE_ENABLE)) continue;

		if((timer.nMODE & MODE_GATE_SELECT) != gate) continue;

		uint32 gateMode = (timer.nMODE & MODE_GATE_MODE);
		if((edgeMode & gateMode) == edgeMode)
		{
			timer.nCOUNT = 0;
			timer.clockRemain = 0;
		}
	}
}

#undef LOG_NAME
#undef STATE_REGS_XML
}
namespace New { template<class T> struct convertible { T v() const { T r; memcpy(&r,this,sizeof r); return r; } operator T() const { return v(); } void operator<<=(T x) { memcpy(this,&x,sizeof x); } }; }
namespace New { namespace Iop { struct CIntc { enum { LINE_RTC0=4,LINE_RTC1=5,LINE_RTC2=6,LINE_RTC3=14,LINE_RTC4=15,LINE_RTC5=16 }; uint32 seen=0; void AssertLine(uint32 l){ seen|=1u<<l; } };



	class CIntc;

	class CRootCounters
	{
	public:
		struct MODE : public convertible<uint32>
		{
			unsigned int en : 1;
			unsigned int unused0 : 2;
			unsigned int tar : 1;
			unsigned int iq1 : 1;
			unsigned int unused1 : 1;
			unsigned int iq2 : 1;
			unsigned int unused2 : 1;
			unsigned int clc : 1;
			unsigned int div : 2; //Assuming it's two bits here, but not sure about that
			unsigned int unused3 : 21;
		};
		static_assert(sizeof(MODE) == sizeof(uint32), "MODE structure size is too small");

		CRootCounters(unsigned int, Iop::CIntc&);
		virtual ~CRootCounters() = default;

		void Reset();


		void Update(unsigned int);

		uint32 ReadRegister(uint32);
		uint32 WriteRegister(uint32, uint32);

		enum
		{
			ADDR_BEGIN1 = 0x1F801100,
			ADDR_END1 = 0x1F80112F,

			ADDR_BEGIN2 = 0x1F801480,
			ADDR_END2 = 0x1F8014AF,
		};

		enum
		{
			CNT0_BASE = 0x1F801100,
			CNT1_BASE = 0x1F801110,
			CNT2_BASE = 0x1F801120,

			CNT3_BASE = 0x1F801480,
			CNT4_BASE = 0x1F801490,
			CNT5_BASE = 0x1F8014A0,
		};

		enum
		{
			CNT_COUNT = 0,
			CNT_MODE = 4,
			CNT_TARGET = 8,
		};

		enum
		{
			MAX_COUNTERS = 6,
		};

		enum COUNTER_SOURCE
		{
			COUNTER_SOURCE_SYSCLOCK = 1,
			COUNTER_SOURCE_PIXEL = 2,
			COUNTER_SOURCE_HLINE = 4,
			COUNTER_SOURCE_HOLD = 8
		};

		enum COUNTER_SCALE
		{
			COUNTER_SCALE_1 = 0,
			COUNTER_SCALE_8 = 1,
			COUNTER_SCALE_16 = 2,
			COUNTER_SCALE_256 = 3
		};

		static const uint32 g_counterInterruptLines[MAX_COUNTERS];
		static const uint32 g_counterBaseAddresses[MAX_COUNTERS];
		static const uint32 g_counterSources[MAX_COUNTERS];
		static const uint32 g_counterSizes[MAX_COUNTERS];
		static const uint32 g_counterMaxScales[MAX_COUNTERS];

	private:
		struct COUNTER
		{
			uint32 count;
			MODE mode;
			uint32 target;
			uint32 clockRemain;
		};

		void DisassembleRead(uint32);
		void DisassembleWrite(uint32, uint32);

		static unsigned int GetCounterIdByAddress(uint32);

		//Ticks are kept aside until one of them can give an interrupt
		void Step(unsigned int);
		void Settle();
		void Plan();
		uint32 GetRatio(unsigned int) const;
		uint32 GetMax(unsigned int) const;

		COUNTER m_counter[MAX_COUNTERS];
		uint32 m_ratios[MAX_COUNTERS] = {}; //0: does not count
		uint32 m_late = 0, m_horizon = 0;
		uint32 m_always = 0; //those that give an interrupt at each step (target 0), one bit each
		unsigned int m_hsyncClocks;
		unsigned int m_pixelClocks;
		Iop::CIntc& m_intc;
	};


#define LOG_NAME ("iop_counters")

#define STATE_REGS_XML ("iop_counters/regs.xml")



// clang-format off
const uint32 CRootCounters::g_counterInterruptLines[MAX_COUNTERS] =
{
	CIntc::LINE_RTC0,
	CIntc::LINE_RTC1,
	CIntc::LINE_RTC2,
	CIntc::LINE_RTC3,
	CIntc::LINE_RTC4,
	CIntc::LINE_RTC5
};

const uint32 CRootCounters::g_counterBaseAddresses[MAX_COUNTERS] =
{
	CNT0_BASE,
	CNT1_BASE,
	CNT2_BASE,
	CNT3_BASE,
	CNT4_BASE,
	CNT5_BASE
};

const uint32 CRootCounters::g_counterSources[MAX_COUNTERS] =
{
	COUNTER_SOURCE_SYSCLOCK | COUNTER_SOURCE_PIXEL | COUNTER_SOURCE_HOLD,
	COUNTER_SOURCE_SYSCLOCK | COUNTER_SOURCE_HLINE | COUNTER_SOURCE_HOLD,
	COUNTER_SOURCE_SYSCLOCK,
	COUNTER_SOURCE_SYSCLOCK | COUNTER_SOURCE_HLINE,
	COUNTER_SOURCE_SYSCLOCK,
	COUNTER_SOURCE_SYSCLOCK
};

const uint32 CRootCounters::g_counterSizes[MAX_COUNTERS] =
{
	16,
	16,
	16,
	32,
	32,
	32
};

const uint32 CRootCounters::g_counterMaxScales[MAX_COUNTERS] =
{
	1,
	1,
	8,
	1,
	256,
	256
};
// clang-format on

CRootCounters::CRootCounters(unsigned int clockFreq, CIntc& intc)
    : m_hsyncClocks(clockFreq / PS2::GS_NTSC_HSYNC_FREQ)
    , m_pixelClocks(clockFreq / PS2::GPU_DOT_CLOCK_FREQ)
    , m_intc(intc)
{
	Reset();
}

unsigned int CRootCounters::GetCounterIdByAddress(uint32 address)
{
	return (address >= ADDR_BEGIN2) ? ((address - CNT3_BASE) / 0x10) + 3 : ((address - CNT0_BASE) / 0x10);
}

void CRootCounters::Reset()
{
	memset(&m_counter, 0, sizeof(m_counter));
	m_late = m_horizon = 0;
}



uint32 CRootCounters::GetRatio(unsigned int i) const
{
	const auto& mode = m_counter[i].mode;
	if(i == 0 && mode.clc) return m_pixelClocks;
	if(((i == 1) || (i == 3)) && mode.clc) return m_hsyncClocks;
	if(i == 2 && (mode.div != COUNTER_SCALE_1))
	{
		assert(mode.div == COUNTER_SCALE_8);
		return 8;
	}
	if((i == 4) || (i == 5))
	{
		switch(mode.div)
		{
		case COUNTER_SCALE_8:
			return 8;
		case COUNTER_SCALE_16:
			return 16;
		case COUNTER_SCALE_256:
			return 256;
		}
	}
	return 1;
}

uint32 CRootCounters::GetMax(unsigned int i) const
{
	const auto& counter = m_counter[i];
	if(g_counterSizes[i] == 16) return counter.mode.tar ? static_cast<uint16>(counter.target) : 0xFFFF;
	return counter.mode.tar ? counter.target : 0xFFFFFFFF;
}

//Steps longer than that are always done at once: none goes through a whole count when the counts are longer
enum
{
	LONG_STEP = 0x4000
};

//Exactly what as many calls of Step would do, but for most of them no interrupt comes: they only move the counts, and
//these are worked out when somebody looks, or when the next step gives an interrupt
void CRootCounters::Update(unsigned int ticks)
{
	m_late += ticks;
	if((m_late < m_horizon) && (ticks < LONG_STEP))
	{
		for(uint32 always = m_always; always != 0; always &= always - 1) m_intc.AssertLine(g_counterInterruptLines[__builtin_ctz(always)]);
		return;
	}
	m_late -= ticks;
	Settle();
	Step(ticks);
	Plan();
}

void CRootCounters::Settle()
{
	if(m_late == 0) return;
	for(unsigned int i = 0; i < MAX_COUNTERS; i++)
	{
		if(m_ratios[i] == 0) continue;
		auto& counter = m_counter[i];
		uint32 totalTicks = counter.clockRemain + m_late;
		uint32 countAdd = totalTicks;
		counter.clockRemain = 0;
		if(m_ratios[i] != 1)
		{
			countAdd = totalTicks / m_ratios[i];
			counter.clockRemain = totalTicks - (countAdd * m_ratios[i]);
		}
		uint32 max = GetMax(i);
		uint64 count = static_cast<uint64>(counter.count) + countAdd;
		if(max == 0)
			count = (g_counterSizes[i] == 16) ? static_cast<uint16>(count) : static_cast<uint32>(count);
		else if(count >= max)
			count = (count >> 32) ? count - max : static_cast<uint32>(count) % max;
		counter.count = static_cast<uint32>(count);
	}
	m_horizon = (m_horizon > m_late) ? m_horizon - m_late : 0;
	m_late = 0;
}

//After a change of the registers. Nothing may be kept aside
void CRootCounters::Plan()
{
	assert(m_late == 0);
	uint64 horizon = 0x40000000;
	m_always = 0;
	for(unsigned int i = 0; i < MAX_COUNTERS; i++)
	{
		const auto& counter = m_counter[i];
		m_ratios[i] = 0;
		if(i == 2 && counter.mode.en) continue;
		m_ratios[i] = GetRatio(i);
		uint32 max = GetMax(i);
		const bool interrupts = counter.mode.iq1 && counter.mode.iq2;
		if(max == 0)
		{
			//The game leaves one like that
			if(interrupts) m_always |= 1 << i;
			continue;
		}
		//Goes round as many times as it likes when nobody is told
		if(!interrupts && (counter.count < max) && (max > LONG_STEP * 2)) continue;
		uint64 left = (counter.count < max) ? static_cast<uint64>(max - counter.count) * m_ratios[i] : 0;
		horizon = std::min<uint64>(horizon, (left > counter.clockRemain) ? left - counter.clockRemain : 0);
	}
	m_horizon = static_cast<uint32>(horizon);
}

void CRootCounters::Step(unsigned int ticks)
{
	for(unsigned int i = 0; i < MAX_COUNTERS; i++)
	{
		auto& counter = m_counter[i];
		if(i == 2 && counter.mode.en) continue;
		//Compute count increment
		uint32 clockRatio = GetRatio(i);
		uint32 totalTicks = counter.clockRemain + ticks;
		uint64 countAdd = totalTicks;
		if(clockRatio == 1)
		{
			counter.clockRemain = 0;
		}
		else
		{
			countAdd = totalTicks / clockRatio;
			counter.clockRemain = totalTicks % clockRatio;
		}
		//Update count
		uint64 counterMax = GetMax(i);
		uint64 counterTemp = static_cast<uint64>(counter.count) + countAdd;
		if(counterTemp >= counterMax)
		{
			counterTemp -= counterMax;
			if(counter.mode.iq1 && counter.mode.iq2)
			{
				m_intc.AssertLine(g_counterInterruptLines[i]);
			}
		}
		if(g_counterSizes[i] == 16)
		{
			counter.count = static_cast<uint16>(counterTemp);
		}
		else
		{
			counter.count = static_cast<uint32>(counterTemp);
		}
	}
}

uint32 CRootCounters::ReadRegister(uint32 address)
{
#ifdef _DEBUG
	DisassembleRead(address);
#endif
	Settle();
	unsigned int counterId = GetCounterIdByAddress(address);
	unsigned int registerId = address & 0x0F;
	assert(counterId < MAX_COUNTERS);
	switch(registerId)
	{
	case CNT_COUNT:
		return m_counter[counterId].count;
		break;
	case CNT_MODE:
		return m_counter[counterId].mode;
		break;
	case CNT_TARGET:
		return m_counter[counterId].target;
		break;
	}
	return 0;
}

uint32 CRootCounters::WriteRegister(uint32 address, uint32 value)
{
#ifdef _DEBUG
	DisassembleWrite(address, value);
#endif
	Settle();
	m_horizon = 0; //to plan again
	unsigned int counterId = GetCounterIdByAddress(address);
	unsigned int registerId = address & 0x0F;
	assert(counterId < MAX_COUNTERS);
	COUNTER& counter = m_counter[counterId];
	switch(registerId)
	{
	case CNT_COUNT:
		counter.count = value;
		break;
	case CNT_MODE:
		counter.mode <<= value;
		break;
	case CNT_TARGET:
		counter.target = value;
		break;
	}
	return 0;
}

void CRootCounters::DisassembleRead(uint32 address)
{
	unsigned int counterId = GetCounterIdByAddress(address);
	unsigned int registerId = address & 0x0F;
	switch(registerId)
	{
	case CNT_COUNT:
		CLog::GetInstance().Print(LOG_NAME, "CNT%d: = COUNT\r\n", counterId);
		break;
	case CNT_MODE:
		CLog::GetInstance().Print(LOG_NAME, "CNT%d: = MODE\r\n", counterId);
		break;
	case CNT_TARGET:
		CLog::GetInstance().Print(LOG_NAME, "CNT%d: = TARGET\r\n", counterId);
		break;
	default:
		CLog::GetInstance().Print(LOG_NAME, "Reading an unknown register (0x%08X).\r\n", address);
		break;
	}
}

void CRootCounters::DisassembleWrite(uint32 address, uint32 value)
{
	unsigned int counterId = GetCounterIdByAddress(address);
	unsigned int registerId = address & 0x0F;
	switch(registerId)
	{
	case CNT_COUNT:
		CLog::GetInstance().Print(LOG_NAME, "CNT%d: COUNT = 0x%04X\r\n", counterId, value);
		break;
	case CNT_MODE:
		CLog::GetInstance().Print(LOG_NAME, "CNT%d: MODE = 0x%08X\r\n", counterId, value);
		break;
	case CNT_TARGET:
		CLog::GetInstance().Print(LOG_NAME, "CNT%d: TARGET = 0x%04X\r\n", counterId, value);
		break;
	default:
		CLog::GetInstance().Print(LOG_NAME, "Writing to an unknown register (0x%08X, 0x%08X).\r\n", address, value);
		break;
	}
}

#undef LOG_NAME
#undef STATE_REGS_XML
} }
static uint32 rnd(){ static uint64 x=88172645463325252ull; x^=x<<13; x^=x>>7; x^=x<<17; return (uint32)(x>>16); }
int main()
{
	long bad=0, steps=0, slow=0, ints=0;
	for(int round=0; round<20000; round++)
	{
		CGSHandler gs; CGSHandler* pg=&gs; CINTC a,b; Old::CTimer o(a,pg); New::CTimer n(b,pg);
		Old::Iop::CIntc ia; New::Iop::CIntc ib; Old::Iop::CRootCounters co(36864000,ia); New::Iop::CRootCounters cn(36864000,ib);
		int size = (rnd()%4==0)?1+rnd()%40000:1+rnd()%5000;
		for(int k=0;k<400;k++)
		{
			steps++;
			uint32 t = rnd()%3? size : 1+rnd()%size;
			o.Count(t*8); n.Count(t*8); co.Update(t); cn.Update(t);
			if(a.seen!=b.seen||a.n!=b.n||ia.seen!=ib.seen) { if(bad++<5) printf("round %d step %d: interrupts %x %x / %x %x\n",round,k,a.seen,b.seen,ia.seen,ib.seen); }
			ints+=__builtin_popcount(a.seen)+__builtin_popcount(ia.seen); a.seen=b.seen=0; ia.seen=ib.seen=0;
			if(rnd()%16==0)
			{
				uint32 i=rnd()%4, r=rnd()%3, v; uint32 A=0x10000000+i*0x800+r*0x10;
				if(r==0) v=rnd(); else if(r==1) v=(rnd()&0xFFF)|(rnd()%4?0x80:0); else v=rnd()%4?rnd():rnd()%300;
				o.SetRegister(A,v); n.SetRegister(A,v);
				uint32 c=rnd()%6, q=(rnd()%3)*4; uint32 C=(c<3?0x1F801100+c*16:0x1F801480+(c-3)*16)+q;
				v=q==4?(rnd()&0x7FFF):rnd()%3?rnd()&0xFFFF:rnd(); if(q==8&&rnd()%4==0) v=rnd()%600; if(q==8&&rnd()%4==0) v=0; if(q==4&&rnd()%3==0) v|=0x58;
				if(q==4&&c==2) v&=~0x400u; // the only scale it knows is 8
				co.WriteRegister(C,v); cn.WriteRegister(C,v);
			}
			if(rnd()%200==0) gs.f = rnd()%2?15625:15734;
			if(rnd()%100==0) { o.NotifyVBlankStart(); n.NotifyVBlankStart(); }
			if(rnd()%8==0||k==399) for(int i=0;i<4;i++) for(int r=0;r<3;r++) if(o.GetRegister(0x10000000+i*0x800+r*16)!=n.GetRegister(0x10000000+i*0x800+r*16)) { if(bad++<9) printf("round %d step %d: timer %d.%d %x %x\n",round,k,i,r,o.GetRegister(0x10000000+i*0x800+r*16),n.GetRegister(0x10000000+i*0x800+r*16)); }
			if(rnd()%8==0||k==399) for(int c=0;c<6;c++) for(int q=0;q<12;q+=4) { uint32 C=(c<3?0x1F801100+c*16:0x1F801480+(c-3)*16)+q; if(co.ReadRegister(C)!=cn.ReadRegister(C)) { if(bad++<9) printf("round %d step %d: counter %d.%d %x %x\n",round,k,c,q,co.ReadRegister(C),cn.ReadRegister(C)); } }
		}
	}
	printf("%ld steps, %ld interrupts, %ld differences\n",steps,ints,bad); return bad!=0;
}
