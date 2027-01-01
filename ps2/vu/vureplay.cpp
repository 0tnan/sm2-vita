// vureplay <k> <file>... : runs the k-th record of each file written by the
// Vita (KeepUnknown of ../port/src/vu1_native.cpp: a VU1 program and what it
// starts from) in Play!'s VU1 on the Mac. With SM2_VU_DUMP=<dir>, Play! writes
// what vuauto.py wants: the same with the outcome.
#include <algorithm>
#include <any>
#include <cfenv>
#include <cstdio>
#include <deque>
#include <fstream>
#include <functional>
#include <future>
#include <iomanip>
#include <iostream>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <variant>
#include <vector>
#define private public
#define protected public
#include "AppConfig.h"
#include "FpUtils.h"
#include "PS2VM.h"
#include "PS2VM_Preferences.h"
#include "PathUtils.h"
#include "gs/GSH_Null.h"
#include "ee/Vpu.h"
#include "ee/Vif1.h"

fs::path CAppConfig::GetBasePath() const
{
	auto p = Framework::PathUtils::GetPersonalDataPath() / "Play Data Files";
	Framework::PathUtils::EnsurePathExists(p);
	return p;
}

int main(int argc, char** argv)
{
	static const size_t RECORD = 64 + 512 + 64 + 2 * 0x4000;
	CAppConfig::GetInstance().RegisterPreferenceInteger(PREF_AUDIO_SPUBLOCKCOUNT, 22);
	auto vm = new CPS2VM();
	vm->Initialize();
	vm->CreateGSHandler(CGSH_Null::GetFactoryFunction());
	vm->Reset();
	vm->m_mailBox.SendCall([]() {}, true); // the machine is made on its own thread
	if(!vm->m_ee) return fprintf(stderr, "no machine\n"), 1;
	fesetround(FE_TOWARDZERO);
	FpUtils::SetDenormalHandlingMode();
	auto& vpu = *vm->m_ee->m_vpu1;
	int k = atoi(argv[1]);
	for(int i = 2; i < argc; i++)
	{
		std::vector<char> r(RECORD);
		std::ifstream f(argv[i], std::ios::binary);
		f.seekg(k * RECORD);
		if(!f.read(r.data(), RECORD)) continue;
		uint32 head[16];
		memcpy(head, r.data(), 64);
		if(head[0] != 0x31555655) return fprintf(stderr, "%s: not a record\n", argv[i]), 1;
		auto& s = vpu.GetContext().m_State;
		memcpy(s.nCOP2, &r[64], 512);
		memcpy(s.nCOP2VI, &r[576], 64);
		memcpy(&s.nCOP2A, head + 12, 16);
		s.nCOP2Q = head[5], s.nCOP2I = head[6], s.nCOP2P = head[7], s.nCOP2CF = head[8], s.nCOP2R = head[9], s.nCOP2MF = head[10], s.nCOP2SF = head[11];
		static_cast<CVif1&>(vpu.GetVif()).m_TOP = head[3], vpu.GetVif().m_ITOP = head[4];
		memcpy(vpu.GetMicroMemory(), &r[640], 0x4000);
		memcpy(vpu.GetVuMemory(), &r[640 + 0x4000], 0x4000);
		vpu.InvalidateMicroProgram();
		vpu.m_vuState = CVpu::VU_STATE_READY;
		vpu.ExecuteMicroProgram(head[1]);
		if(!vpu.IsVuReady()) fprintf(stderr, "%s record %d: still running\n", argv[i], k);
	}
	fflush(nullptr);
	_Exit(0);
}
