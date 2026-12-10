#pragma once
// 불변식 검사 (Base 모듈). Axiontela Diagnostics 의 단언을 그대로 쓴다 (처리기 · Debug/Release 규칙이 같다).
//
//   CYTORYTA_ASSERT(cond, "msg")  Debug (또는 AXIONTELA_ENABLE_ASSERTS=1) 에서만 평가.
//   CYTORYTA_VERIFY(cond, "msg")  항상 평가. 실패하면 로그 후 중단 (처리기가 반환하면 계속 — 시험 전용).
//
// 외부 입력의 오류는 단언하지 않고 Result 로 돌려준다 (base/Error.hpp).

#include <string_view>

#include <axiontela/diagnostics/Assert.hpp>

#include <cytoryta/base/Types.hpp>

#define CYTORYTA_ENABLE_ASSERTS AXIONTELA_ENABLE_ASSERTS
#define CYTORYTA_ASSERT(cond, msg) AXIONTELA_ASSERT(cond, msg)
#define CYTORYTA_VERIFY(cond, msg) AXIONTELA_VERIFY(cond, msg)

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

// 진단 로그 (Axiontela log 로 보낸다, 범주 "cytoryta.<category>"). 단언과 달리 실행을 멈추지 않는다.
void logWarning(std::string_view category, std::string_view message);
void logError(std::string_view category, std::string_view message);
void logDebug(std::string_view category, std::string_view message);

} // namespace cytoryta
