#include "pdf_dss.hpp"

#include <algorithm>
#include <limits>

#include <qpdf/Pipeline.hh>
#include <qpdf/QPDF.hh>
#include <qpdf/QPDFExc.hh>

namespace cydoclab::detail {
namespace {

class BoundedStream final : public Pipeline {
public:
    explicit BoundedStream(std::size_t limit) : Pipeline("DSS evidence", nullptr), limit_(limit) {}
    void write(const unsigned char* data, std::size_t size) override {
        if (size == 0) return;
        if (size > limit_ - bytes.size()) {
            exceeded = true;
            throw Error(ErrorCode::limit, "DSS decoded stream exceeds its byte limit");
        }
        bytes.insert(bytes.end(), data, data + size);
    }
    void finish() override {}

    bool exceeded = false;
    std::vector<std::uint8_t> bytes;

private:
    std::size_t limit_;
};

template <class T>
void add_once(std::vector<T>& values, const T& value) {
    if (std::ranges::find(values, value) == values.end()) values.push_back(value);
}

} // namespace

PdfDssInventory::PdfDssInventory(const PdfSignatureOptions& options, PdfSignatureReport& report)
    : options_(options), report_(report), remaining_(options.max_dss_decoded_bytes),
      visits_(options.pdf.max_indicator_nodes) {}

void PdfDssInventory::read(QPDF& pdf, std::optional<std::size_t> revision, bool latest) {
    auto dss = pdf.getRoot().getKey("/DSS");
    if (dss.isNull()) return;
    if (revision) add_once(report_.dss_revisions, *revision);
    const auto warn = [&](std::string message) {
        report_.dss_inventory_complete = false;
        add_once(report_.warnings, message);
    };
    if (!dss.isDictionary()) {
        warn("The PDF catalog DSS entry is not a dictionary");
        return;
    }
    std::map<std::pair<PdfDssEvidenceKind, PdfObjectRef>, std::size_t> observed;
    const auto read_stream = [&](QPDFObjectHandle stream, const char* key, PdfDssEvidenceKind kind,
                                 const std::string& vri, bool has_tu = false) {
        if (visits_ == 0) {
            warn("DSS inventory exceeded its traversal limit");
            return;
        }
        --visits_;
        if (!stream.isIndirect() || !stream.isStream()) {
            warn(std::string("DSS validation data entry does not reference a stream: ") + key);
            return;
        }
        const auto id = stream.getObjGen();
        const PdfObjectRef ref{id.getObj(), id.getGen()};
        const auto existing = observed.find({kind, ref});
        std::size_t record = 0;
        if (existing != observed.end()) {
            record = existing->second;
        } else {
            PdfDssEvidence evidence;
            evidence.kind = kind;
            evidence.object = ref;
            auto dictionary = stream.getDict();
            const auto length = dictionary.getKey("/Length");
            BoundedStream decoded(std::min(options_.max_dss_stream_bytes, remaining_));
            if (!dictionary.getKey("/F").isNull() || !dictionary.getKey("/FFilter").isNull()) {
                evidence.status = PdfDssEvidenceStatus::unsupported;
                evidence.diagnostic = "DSS external streams are unsupported";
            } else if (length.isInteger() && length.getIntValue() >= 0 &&
                static_cast<std::uint64_t>(length.getIntValue()) > options_.max_dss_stream_bytes) {
                evidence.status = PdfDssEvidenceStatus::limit_exceeded;
                evidence.diagnostic = "DSS encoded stream exceeds its byte limit";
            } else {
                bool success = false;
                try {
                    success = stream.pipeStreamData(&decoded, nullptr, 0, qpdf_dl_generalized, true, false);
                } catch (const Error& error) {
                    evidence.diagnostic = error.what();
                } catch (const QPDFExc& error) {
                    evidence.diagnostic = error.what();
                }
                remaining_ -= decoded.bytes.size();
                if (decoded.exceeded) {
                    evidence.status = PdfDssEvidenceStatus::limit_exceeded;
                    evidence.diagnostic = "DSS decoded stream exceeds its byte limit";
                } else if (success && !decoded.bytes.empty()) {
                    evidence.status = PdfDssEvidenceStatus::decoded;
                    evidence.sha256 = sha256(decoded.bytes);
                    evidence.decoded_bytes = decoded.bytes.size();
                } else if (evidence.diagnostic.empty()) {
                    evidence.diagnostic = "DSS stream could not be decoded";
                }
            }
            if (evidence.status != PdfDssEvidenceStatus::decoded) warn("At least one DSS stream could not be inventoried");
            const auto identity = std::tuple(kind, ref, evidence.sha256.empty() ? evidence.diagnostic : evidence.sha256);
            const auto known = records_.find(identity);
            if (known != records_.end()) {
                record = known->second;
            } else {
                if (material_.size() >= options_.max_dss_entries) {
                    warn("DSS inventory exceeded its evidence entry limit");
                    return;
                }
                record = material_.size();
                records_.emplace(identity, record);
                material_.push_back(evidence.status == PdfDssEvidenceStatus::decoded ? std::move(decoded.bytes) : std::vector<std::uint8_t>{});
                report_.dss_evidence.push_back(std::move(evidence));
            }
            observed.emplace(std::pair(kind, ref), record);
        }
        auto& evidence = report_.dss_evidence[record];
        evidence.present_in_latest |= latest;
        evidence.present_in_dss_array |= vri.empty();
        if (revision) {
            add_once(evidence.revisions, *revision);
            if (vri.empty()) add_once(evidence.dss_array_revisions, *revision);
        }
        if (!vri.empty()) {
            const auto vri_name = vri.substr(1);
            add_once(evidence.vri_keys, vri_name);
            if (kind == PdfDssEvidenceKind::vri_timestamp) {
                evidence.timestamp_locations.push_back({vri_name, revision, has_tu});
            }
        }
    };
    const auto read_array = [&](QPDFObjectHandle dictionary, const char* key, PdfDssEvidenceKind kind,
                                const std::string& vri) {
        auto array = dictionary.getKey(key);
        if (array.isNull()) return;
        if (!array.isArray()) {
            warn(std::string("DSS validation data entry is not an array: ") + key);
            return;
        }
        const auto count = array.getArrayNItems();
        int index = 0;
        for (; index < count && visits_ != 0; ++index) {
            read_stream(array.getArrayItem(index), key, kind, vri);
        }
        if (index < count) warn("DSS inventory exceeded its traversal limit");
    };
    const auto read = [&](QPDFObjectHandle dictionary, const std::string& key) {
        read_array(dictionary, key.empty() ? "/Certs" : "/Cert", PdfDssEvidenceKind::certificate, key);
        read_array(dictionary, key.empty() ? "/CRLs" : "/CRL", PdfDssEvidenceKind::crl, key);
        read_array(dictionary, key.empty() ? "/OCSPs" : "/OCSP", PdfDssEvidenceKind::ocsp, key);
    };
    read(dss, {});
    auto vri = dss.getKey("/VRI");
    if (!vri.isNull() && !vri.isDictionary()) {
        warn("The DSS VRI entry is not a dictionary");
    } else if (vri.isDictionary()) {
        for (const auto& key : vri.getKeys()) {
            if (visits_ == 0) {
                warn("DSS inventory exceeded its VRI traversal limit");
                break;
            }
            --visits_;
            auto entry = vri.getKey(key);
            if (!entry.isDictionary()) {
                warn("A DSS VRI entry is not a dictionary");
                continue;
            }
            read(entry, key);
            auto timestamp = entry.getKey("/TS");
            if (!timestamp.isNull()) {
                read_stream(timestamp, "/TS", PdfDssEvidenceKind::vri_timestamp, key, !entry.getKey("/TU").isNull());
            }
        }
    }
}

} // namespace cydoclab::detail
