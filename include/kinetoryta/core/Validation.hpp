#pragma once
// 검증 보고서 (Core 모듈) — Skeleton · Graph · State Machine · 파일 검증이 같은 형식으로 문제를 모은다.
// 오류 (Error) 가 하나라도 있으면 그 정의는 쓸 수 없다. 경고 (Warning) 는 동작은 하지만 의도와 다를 수 있다.
// 스레드 안전: 값 타입.

#include <string>
#include <vector>

#include <kinetoryta/core/Types.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

enum class IssueSeverity : u8 { Warning, Error };

struct ValidationIssue {
    IssueSeverity severity = IssueSeverity::Error;
    ErrorCode code = ErrorCode::ValidationFailed;
    u32 object = kInvalidIndex; // 문제의 대상 (뼈 · 노드 · 상태 번호). 없으면 kInvalidIndex
    std::string message;
};

class ValidationReport {
public:
    void error(u32 object, std::string message, ErrorCode code = ErrorCode::ValidationFailed) {
        m_issues.push_back({IssueSeverity::Error, code, object, std::move(message)});
    }
    void warning(u32 object, std::string message) {
        m_issues.push_back({IssueSeverity::Warning, ErrorCode::ValidationFailed, object, std::move(message)});
    }
    [[nodiscard]] bool ok() const noexcept {
        for (const auto& i : m_issues) {
            if (i.severity == IssueSeverity::Error) {
                return false;
            }
        }
        return true;
    }
    [[nodiscard]] const std::vector<ValidationIssue>& issues() const noexcept { return m_issues; }
    // 첫 오류를 Error 로 (없으면 성공)
    [[nodiscard]] Status toStatus(std::string_view context) const;
    [[nodiscard]] std::string describe() const;

private:
    std::vector<ValidationIssue> m_issues;
};

} // namespace kinetoryta
