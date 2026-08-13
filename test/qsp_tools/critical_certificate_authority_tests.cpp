#include <critical_points.hpp>

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace {

namespace critical = qsp_tools::critical_point;
namespace qi = quest_qsvt::intervals;

using interval_type = critical::interval_t<double>;
using evidence_type = critical::RootEvidence;
using evidence_domains_type = critical::RootEvidenceDomains<double>;
using contractor_result_type = critical::ContractorResult<double>;
using vector_box_type = critical::IntervalBox<double, 2>;
using vector_contractor_result_type =
		critical::VectorContractorResult<double, 2>;
using root_type = critical::RootEnclosure<double>;
using zero_region_type = critical::NonIsolatedZeroRegion<double>;
using unresolved_type = critical::UnresolvedRegion<double>;
using statistics_type = critical::IsolationStatistics;
using root_report_type = critical::RootIsolationReport<double>;
using classification_evidence_type =
		critical::OneSidedClassificationEvidence<double>;
using critical_point_type = critical::CriticalPoint<double>;
using critical_report_type = critical::CriticalPointReport<double>;
using contractor_issuer_type = critical::contractor_detail::ContractorIssuer;
using root_issuer_type = critical::root_isolation_detail::RootIsolationIssuer;
using critical_issuer_type =
		critical::critical_finder_detail::CriticalPointIssuer;

static_assert(std::default_initializable<evidence_type>);
static_assert(std::default_initializable<evidence_domains_type>);
static_assert(std::default_initializable<statistics_type>);
static_assert(!std::default_initializable<contractor_issuer_type>);
static_assert(!std::default_initializable<root_issuer_type>);
static_assert(!std::default_initializable<critical_issuer_type>);

static_assert(
		!std::constructible_from<evidence_type,
                             std::optional<critical::RootExistenceEvidence>,
                             std::optional<critical::RootUniquenessEvidence>>);
static_assert(!std::constructible_from<contractor_result_type,
                                       qi::interval_union<double>,
                                       critical::ContractorOutcome,
                                       critical::ContractorProvenance,
                                       evidence_type>);
static_assert(!std::constructible_from<vector_contractor_result_type,
                                       std::vector<vector_box_type>,
                                       critical::ContractorOutcome,
                                       critical::ContractorProvenance,
                                       evidence_type>);
static_assert(!std::constructible_from<evidence_domains_type,
                                       std::optional<interval_type>,
                                       std::optional<interval_type>>);
static_assert(
		!std::constructible_from<root_type,
                             interval_type,
                             evidence_type,
                             evidence_domains_type,
                             std::vector<critical::ContractorProvenance>,
                             bool,
                             std::uint64_t>);
static_assert(
		!std::constructible_from<zero_region_type, interval_type, std::uint64_t>);
static_assert(
		!std::constructible_from<unresolved_type,
                             interval_type,
                             critical::UnresolvedReason,
                             evidence_type,
                             evidence_domains_type,
                             std::vector<critical::ContractorProvenance>,
                             std::uint64_t,
                             std::size_t,
                             std::size_t>);
static_assert(
		!std::constructible_from<statistics_type,
                             std::vector<std::uint64_t>,
                             std::size_t,
                             std::size_t,
                             std::array<std::size_t, 4>,
                             std::array<std::array<std::size_t, 5>, 4>,
                             std::size_t,
                             std::size_t,
                             std::size_t,
                             std::size_t,
                             std::size_t,
                             std::size_t,
                             std::size_t,
                             std::size_t>);
static_assert(!std::constructible_from<root_report_type,
                                       std::vector<root_type>,
                                       std::vector<zero_region_type>,
                                       std::vector<unresolved_type>,
                                       statistics_type>);
static_assert(
		!std::constructible_from<classification_evidence_type,
                             interval_type,
                             interval_type,
                             interval_type,
                             interval_type,
                             interval_type,
                             interval_type,
                             interval_type,
                             interval_type,
                             interval_type,
                             interval_type,
                             interval_type,
                             interval_type,
                             interval_type,
                             interval_type,
                             std::optional<interval_type>,
                             std::optional<interval_type>,
                             std::optional<critical::ClassificationProofKind>,
                             std::optional<interval_type>>);
static_assert(!std::constructible_from<critical_point_type,
                                       interval_type,
                                       critical::CriticalPointType,
                                       classification_evidence_type>);
static_assert(!std::constructible_from<critical_report_type,
                                       std::vector<critical_point_type>,
                                       root_report_type>);

static_assert(std::copy_constructible<evidence_type>);
static_assert(std::copy_constructible<contractor_result_type>);
static_assert(std::copy_constructible<vector_contractor_result_type>);
static_assert(std::copy_constructible<evidence_domains_type>);
static_assert(std::copy_constructible<root_type>);
static_assert(std::copy_constructible<zero_region_type>);
static_assert(std::copy_constructible<unresolved_type>);
static_assert(std::copy_constructible<statistics_type>);
static_assert(std::copy_constructible<root_report_type>);
static_assert(std::copy_constructible<classification_evidence_type>);
static_assert(std::copy_constructible<critical_point_type>);
static_assert(std::copy_constructible<critical_report_type>);

}  // namespace
