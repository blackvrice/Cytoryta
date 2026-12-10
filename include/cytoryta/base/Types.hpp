#pragma once
// 기본 타입 (Base 모듈). Axiontela 의 고정 폭 정수 별칭을 그대로 쓴다 — 다시 정의하지 않는다.
//
// 모든 Cytoryta 선언은 inline namespace `cytoryta::abi_v<MAJOR>_<MINOR>` 안에 있다 (base/Version.hpp).
// 사용자는 `cytoryta::` 로 쓴다.

#include <axiontela/base/Types.hpp>

#include <cytoryta/base/Version.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

using axiontela::f32;
using axiontela::f64;
using axiontela::i16;
using axiontela::i32;
using axiontela::i64;
using axiontela::i8;
using axiontela::u16;
using axiontela::u32;
using axiontela::u64;
using axiontela::u8;
using axiontela::usize;

// 단조 증가 틱 · 변경 순번. 0 = "아무것도 일어나기 전". 컴포넌트 풀의 changed/added 기록과 Query 의 changedSince 가
// 이 값을 비교한다. Simulation 은 틱마다 1 씩 올린다. (Genesyra sim::Tick 과 같은 표현)
using Tick = u64;

// 프로세스 안에서 World 를 구분하는 번호. 0 은 무효. 저장 · 전송하지 않는다 (실행마다 달라질 수 있다).
using WorldId = u32;
inline constexpr WorldId kInvalidWorldId = 0;

} // namespace cytoryta
