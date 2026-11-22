// Included after the CMS, certificate and PDF fixture builders.

std::string base64(std::span<const unsigned char> bytes) {
    std::string result(4 * ((bytes.size() + 2) / 3) + 1, '\0');
    const int length = EVP_EncodeBlock(reinterpret_cast<unsigned char*>(result.data()), bytes.data(), static_cast<int>(bytes.size()));
    require(length > 0, "Could not encode fixture XML in base64");
    result.resize(static_cast<std::size_t>(length));
    return result;
}

std::string digital_id(X509* cert) {
    return "<DigitalId><X509Certificate>" + base64(der_encode<i2d_X509>(cert)) + "</X509Certificate></DigitalId>";
}

std::string fixture_xml_digest(const void* bytes, std::size_t length) {
    std::array<unsigned char, 32> digest{};
    unsigned int size = 0;
    require(EVP_Digest(bytes, length, digest.data(), &size, EVP_sha256(), nullptr) == 1 &&
            size == digest.size(), "Could not compute fixture XML digest");
    return base64(digest);
}

std::string sign_list(std::string unsigned_xml, X509* certificate, EVP_PKEY* key, std::string_view signing_time = {}) {
    constexpr std::string_view ds = "http://www.w3.org/2000/09/xmldsig#";
    constexpr std::string_view canonical = "http://www.w3.org/2001/10/xml-exc-c14n#";
    constexpr std::string_view xades = "http://uri.etsi.org/01903/v1.3.2#";
    std::string properties_reference, archive_object, signature_id;
    if (!signing_time.empty()) {
        const auto certificate_der = der_encode<i2d_X509>(certificate);
        const auto ds_ns = " xmlns:ds=\"" + std::string(ds) + "\"";
        const auto xades_ns = " xmlns:x=\"" + std::string(xades) + "\"";
        const auto properties = "<x:SignedProperties" + xades_ns + " Id=\"archive-properties\"><x:SignedSignatureProperties>"
            "<x:SigningTime>" + std::string(signing_time) + "</x:SigningTime><x:SigningCertificateV2><x:Cert><x:CertDigest>"
            "<ds:DigestMethod" + ds_ns + " Algorithm=\"http://www.w3.org/2001/04/xmlenc#sha256\"></ds:DigestMethod>"
            "<ds:DigestValue" + ds_ns + ">" + fixture_xml_digest(certificate_der.data(), certificate_der.size()) + "</ds:DigestValue>"
            "</x:CertDigest></x:Cert></x:SigningCertificateV2></x:SignedSignatureProperties></x:SignedProperties>";
        properties_reference = "<ds:Reference Type=\"http://uri.etsi.org/01903#SignedProperties\" URI=\"#archive-properties\">"
            "<ds:Transforms><ds:Transform Algorithm=\"" + std::string(canonical) + "\"></ds:Transform></ds:Transforms>"
            "<ds:DigestMethod Algorithm=\"http://www.w3.org/2001/04/xmlenc#sha256\"></ds:DigestMethod><ds:DigestValue>" +
            fixture_xml_digest(properties.data(), properties.size()) + "</ds:DigestValue></ds:Reference>";
        signature_id = " Id=\"archive-signature\"";
        archive_object = "<ds:Object><x:QualifyingProperties" + xades_ns + " Target=\"#archive-signature\">" +
            properties + "</x:QualifyingProperties></ds:Object>";
    }
    const auto info = "<ds:SignedInfo xmlns:ds=\"" + std::string(ds) + "\"><ds:CanonicalizationMethod Algorithm=\"" +
        std::string(canonical) + "\"></ds:CanonicalizationMethod><ds:SignatureMethod Algorithm=\"http://www.w3.org/2001/04/xmldsig-more#rsa-sha256\">"
        "</ds:SignatureMethod><ds:Reference URI=\"\"><ds:Transforms><ds:Transform Algorithm=\"http://www.w3.org/2000/09/xmldsig#enveloped-signature\">"
        "</ds:Transform><ds:Transform Algorithm=\"" + std::string(canonical) + "\"></ds:Transform></ds:Transforms>"
        "<ds:DigestMethod Algorithm=\"http://www.w3.org/2001/04/xmlenc#sha256\"></ds:DigestMethod><ds:DigestValue>" +
        fixture_xml_digest(unsigned_xml.data(), unsigned_xml.size()) + "</ds:DigestValue></ds:Reference>" +
        properties_reference + "</ds:SignedInfo>";
    const auto context = own<EVP_MD_CTX_free>(EVP_MD_CTX_new());
    std::size_t signature_size = 0;
    const auto* input = reinterpret_cast<const unsigned char*>(info.data());
    require(context && EVP_DigestSignInit(context.get(), nullptr, EVP_sha256(), nullptr, key) == 1 &&
            EVP_DigestSign(context.get(), nullptr, &signature_size, input, info.size()) == 1, "Could not initialize fixture XML signing");
    std::vector<unsigned char> signature(signature_size);
    require(EVP_DigestSign(context.get(), signature.data(), &signature_size, input, info.size()) == 1, "Could not sign fixture XML");
    signature.resize(signature_size);
    unsigned_xml.insert(unsigned_xml.rfind("</TrustServiceStatusList>"), "<ds:Signature xmlns:ds=\"" + std::string(ds) +
        "\"" + signature_id + ">" + info + "<ds:SignatureValue>" + base64(signature) + "</ds:SignatureValue><ds:KeyInfo><ds:X509Data><ds:X509Certificate>" +
        base64(der_encode<i2d_X509>(certificate)) + "</ds:X509Certificate></ds:X509Data></ds:KeyInfo>" + archive_object + "</ds:Signature>");
    return unsigned_xml;
}

std::string list_xml(bool lotl, std::string_view scheme_tail, std::string_view content, std::uint64_t sequence = 11,
                     std::string_view issued = "2026-11-01T00:00:00Z", std::string_view next = "2027-04-01T00:00:00Z",
                     std::string_view national_territory = "FR") {
    const auto type = lotl ? "EUlistofthelists" : "EUgeneric";
    const auto territory = lotl ? "EU" : std::string(national_territory);
    const auto next_field = next.empty() ? std::string{} : "<dateTime>" + std::string(next) + "</dateTime>";
    return "<TrustServiceStatusList xmlns=\"http://uri.etsi.org/02231/v2#\"><SchemeInformation>"
        "<TSLVersionIdentifier>6</TSLVersionIdentifier><TSLSequenceNumber>" + std::to_string(sequence) + "</TSLSequenceNumber>"
        "<TSLType>http://uri.etsi.org/TrstSvc/TrustedList/TSLType/" + std::string(type) + "</TSLType><SchemeTerritory>" +
        territory + "</SchemeTerritory>" + std::string(scheme_tail) +
        "<ListIssueDateTime>" + std::string(issued) + "</ListIssueDateTime><NextUpdate>" + next_field +
        "</NextUpdate></SchemeInformation>" + std::string(content) + "</TrustServiceStatusList>";
}

void write_test_xml(const std::filesystem::path& path, std::string_view value) {
    std::ofstream stream(path, std::ios::binary);
    stream << value;
    require(static_cast<bool>(stream), "Could not write fixture XML");
}

std::string sync_scheme_pointer(std::string_view country, std::string_view url, std::initializer_list<X509*> signers) {
    const auto type = country == "EU" ? "EUlistofthelists" : "EUgeneric";
    std::string identities;
    for (auto* signer : signers) identities += "<ServiceDigitalIdentity>" + digital_id(signer) + "</ServiceDigitalIdentity>";
    return "<OtherTSLPointer><ServiceDigitalIdentities>" + identities + "</ServiceDigitalIdentities><TSLLocation>" +
        std::string(url) + "</TSLLocation><AdditionalInformation><OtherInformation><TSLType>"
        "http://uri.etsi.org/TrstSvc/TrustedList/TSLType/" + type + "</TSLType></OtherInformation><OtherInformation>"
        "<SchemeTerritory>" + std::string(country) + "</SchemeTerritory></OtherInformation>"
        "<OtherInformation><x:MimeType xmlns:x=\"http://uri.etsi.org/02231/v2/additionaltypes#\">"
        "application/vnd.etsi.tsl+xml</x:MimeType></OtherInformation></AdditionalInformation></OtherTSLPointer>";
}

#ifdef CYDOCLAB_EIDAS_SYNC_ENABLED
void test_eidas_sync() {
    using namespace std::chrono;
    using namespace std::string_literals;
    using Mode = EidasSyncMode;
    using Source = EidasSyncSource;
    const auto now = system_clock::now();
    const auto date = [&](int offset) {
        const year_month_day calendar{floor<days>(now) + days(offset)};
        std::ostringstream out;
        out << static_cast<int>(calendar.year()) << '-' << std::setfill('0') << std::setw(2)
            << static_cast<unsigned>(calendar.month()) << '-' << std::setw(2) << static_cast<unsigned>(calendar.day()) << "T00:00:00Z";
        return out.str();
    };
    const auto authority_key = key();
    const auto authority = certificate("Sync fixture issuer", authority_key.get(), 80);
    const auto rsa = [] {
        auto result = own<EVP_PKEY_free>(EVP_PKEY_Q_keygen(nullptr, nullptr, "RSA", std::size_t{2048}));
        require(static_cast<bool>(result), "Could not generate a fixture sync key");
        return result;
    };
    const auto signer = [&](EVP_PKEY* key_value, long serial) {
        auto cert = certificate("Sync fixture signer", key_value, serial, authority.get(), authority_key.get());
        const auto clock = system_clock::to_time_t(now);
        require(ASN1_TIME_adj(X509_getm_notBefore(cert.get()), clock, -300, 0) &&
                ASN1_TIME_adj(X509_getm_notAfter(cert.get()), clock, 100, 0) &&
                X509_sign(cert.get(), authority_key.get(), EVP_sha256()) > 0, "Could not set fixture sync certificate validity");
        return cert;
    };
    const auto a_key = rsa(), b_key = rsa(), c_key = rsa();
    const auto a = signer(a_key.get(), 81), b = signer(b_key.get(), 82), c = signer(c_key.get(), 83);
    EidasSyncOptions options;
    const auto stamp = time_point_cast<nanoseconds>(steady_clock::now()).time_since_epoch().count();
    options.cache_directory = "cydoclab-eidas-sync-" + std::to_string(stamp);
    options.lotl_location = "https://lists.example.test/lotl/eu-lotl.xml";
    options.official_journal_url = "https://journal.example.test/initial";
    options.lotl_signer_sha256 = {sha256(der_encode<i2d_X509>(a.get()))};
    options.territories = {"FR"};
    struct Cleanup {
        std::filesystem::path directory;
        ~Cleanup() {
            std::error_code error;
            for (const auto* name : {"trusted-lists.bin", "trusted-lists.pending", "trusted-lists.lock"}) {
                std::filesystem::remove(directory / name, error);
            }
            std::filesystem::remove(directory, error);
        }
    } cleanup{options.cache_directory};
    const auto new_lotl = "https://lists.example.test/lotl/current.xml"s;
    const auto p1 = "https://lists.example.test/lotl/pivot-1.xml"s;
    const auto p2 = "https://lists.example.test/lotl/pivot-2.xml"s;
    const auto new_oj = "https://journal.example.test/rotated"s;
    const auto fr = "https://fr.example.test/tl.xml"s;
    const auto new_fr = "https://fr.example.test/tl-v6.xml"s;
    const auto lotl = [&](std::uint64_t sequence, int issued, int next, X509* signer_cert, EVP_PKEY* signing_key,
                          std::string_view pointers, std::initializer_list<std::string_view> links) {
        std::string information = "<SchemeInformationURI>";
        for (const auto link : links) information += "<URI>" + std::string(link) + "</URI>";
        information += "</SchemeInformationURI><PointersToOtherTSL>" + std::string(pointers) + "</PointersToOtherTSL>";
        return sign_list(list_xml(true, information, {}, sequence, date(issued), date(next)), signer_cert, signing_key);
    };
    const auto national = [&](std::uint64_t sequence, int issued, X509* signer_cert, EVP_PKEY* signing_key) {
        return sign_list(list_xml(false, {}, {}, sequence, date(issued), date(14)), signer_cert, signing_key);
    };
    const auto direct = lotl(40, -4, 14, a.get(), a_key.get(),
        sync_scheme_pointer("EU", options.lotl_location, {a.get()}) + sync_scheme_pointer("FR", fr, {a.get()}),
        {options.official_journal_url});
    std::map<std::string, std::string, std::less<>> responses{
        {options.lotl_location, direct}, {fr, national(19, -4, a.get(), a_key.get())}
    };
    std::vector<std::string> requested;
    const EidasListFetcher transport = [&](std::string_view url, std::size_t max_bytes, seconds) {
        requested.emplace_back(url);
        const auto found = responses.find(url);
        if (found == responses.end()) throw Error(ErrorCode::io, "Simulated network failure");
        require(found->second.size() <= max_bytes, "Fixture exceeds the sync byte limit");
        return std::vector<std::uint8_t>(found->second.begin(), found->second.end());
    };
    auto first = EidasTrustCache::synchronize(options, Mode::automatic, transport);
    require(first.source == Source::refreshed && first.trust.lotl().sequence == 40 &&
            first.trust.lists().front().sequence == 19 && requested.size() == 2, "Initial eIDAS refresh should publish an authenticated cache");
    requested.clear();
    require(EidasTrustCache::synchronize(options, Mode::automatic, transport).source == Source::cache && requested.empty(),
            "A current eIDAS cache should avoid network requests until refresh is due");
    responses[p1] = lotl(30, -50, -35, a.get(), a_key.get(),
        sync_scheme_pointer("EU", options.lotl_location, {a.get(), b.get()}), {p1, options.official_journal_url});
    responses[p2] = lotl(35, -30, -15, b.get(), b_key.get(),
        sync_scheme_pointer("EU", new_lotl, {b.get(), c.get()}), {p2, p1, options.official_journal_url});
    const auto rotated = lotl(41, -2, 14, c.get(), c_key.get(),
        sync_scheme_pointer("EU", new_lotl, {b.get(), c.get()}) + sync_scheme_pointer("FR", new_fr, {c.get()}),
        {new_oj, p2, p1, options.official_journal_url});
    responses[options.lotl_location] = rotated;
    responses[new_lotl] = rotated;
    responses[new_fr] = national(20, -2, c.get(), c_key.get());
    const auto synced = EidasTrustCache::synchronize(options, Mode::force, transport);
    require(synced.source == Source::refreshed && synced.pivots.size() == 2 && synced.pivots[0].sequence == 30 &&
            synced.pivots[1].sequence == 35 && synced.trust.lotl().location == new_lotl &&
            synced.newer_official_journal_url == new_oj && synced.trust.lists()[0].sequence == 20 &&
            requested == std::vector<std::string>{options.lotl_location, p1, p2, new_lotl, new_fr},
            "Two archived pivots should authenticate rotation and relocate the authoritative LOTL and TSL");
    requested.clear();
    responses[new_lotl] = direct;
    const auto old_lotl = EidasTrustCache::synchronize(options, Mode::force, transport);
    require(old_lotl.source == Source::cache_after_failed_refresh && old_lotl.refresh_error == ErrorCode::integrity &&
            old_lotl.trust.lotl().sequence == 41 && requested == std::vector<std::string>{new_lotl},
            "A previously valid LOTL must be rejected before its national lists are fetched");
    requested.clear();
    require(EidasTrustCache::synchronize(options, Mode::automatic, transport).source == Source::cache_after_failed_refresh &&
            requested.empty(), "Failed refresh retry time should be persisted");
    responses[new_lotl] = lotl(99, -1, 14, a.get(), a_key.get(),
        sync_scheme_pointer("EU", options.lotl_location, {a.get()}), {options.official_journal_url});
    require(EidasTrustCache::synchronize(options, Mode::force, transport).refresh_error == ErrorCode::integrity &&
            requested == std::vector<std::string>{new_lotl}, "A retired signer must not bypass pivot-chain rollback with a higher sequence");
    requested.clear();
    responses[new_lotl] = rotated;
    responses[new_fr] = national(19, -1, c.get(), c_key.get());
    const auto old_fr = EidasTrustCache::synchronize(options, Mode::force, transport);
    require(old_fr.refresh_error == ErrorCode::integrity && old_fr.trust.lists()[0].sequence == 20 &&
            requested == std::vector<std::string>{new_lotl, new_fr},
            "A valid signature and a new location must not bypass a national sequence floor");
    responses[new_fr] = national(20, -1, c.get(), c_key.get());
    require(EidasTrustCache::synchronize(options, Mode::force, transport).refresh_error == ErrorCode::integrity,
            "Different signed content at the same national sequence must be rejected");
    requested.clear();
    responses[new_lotl] = lotl(42, -1, 14, c.get(), c_key.get(), sync_scheme_pointer("EU", new_lotl, {c.get()}),
        {"https://unapproved.example.test/pivot.xml", options.official_journal_url});
    require(EidasTrustCache::synchronize(options, Mode::force, transport).refresh_error == ErrorCode::integrity &&
            requested == std::vector<std::string>{new_lotl}, "An unapproved pivot URL must never be requested");
    responses.clear();
    require(EidasTrustCache::synchronize(options, Mode::force, transport).refresh_error == ErrorCode::io,
            "A transport failure must leave the authenticated cache available");
    write_test_xml(options.cache_directory / "trusted-lists.pending", "interrupted write");
    requested.clear();
    const auto offline = EidasTrustCache::synchronize(options, Mode::cache_only, transport);
    require(offline.source == Source::cache && offline.trust.lotl().sequence == 41 && offline.trust.lists()[0].sequence == 20 &&
            requested.empty(), "The committed cache must survive an incomplete cache replacement");

    const auto de = "https://de.example.test/tl.xml"s;
    responses[new_lotl] = lotl(42, -1, 14, c.get(), c_key.get(),
        sync_scheme_pointer("EU", new_lotl, {b.get(), c.get()}) + sync_scheme_pointer("FR", new_fr, {c.get()}) +
        sync_scheme_pointer("DE", de, {b.get()}), {new_oj, p2, p1, options.official_journal_url});
    options.territories.clear();
    const auto discovered = EidasTrustCache::synchronize(options, Mode::force, transport);
    require(discovered.source == Source::refreshed && discovered.trust.lotl().sequence == 42 &&
            discovered.trust.lists().size() == 1 && discovered.national_failures.size() == 2 &&
            discovered.national_failures[0].territory == "FR" && discovered.national_failures[0].used_cached_list &&
            discovered.national_failures[1].territory == "DE" && !discovered.national_failures[1].used_cached_list,
            "Discovery should retain an authorized current TSL and report unavailable jurisdictions");
    requested.clear();
    const auto partial = EidasTrustCache::synchronize(options, Mode::cache_only, transport);
    require(partial.trust.lists().size() == 1 && partial.national_failures.size() == 2 && requested.empty(),
            "Partial discovery results and their diagnostics should survive a cache reload");

    options.territories = {"FR"};
    responses[new_lotl] = lotl(43, 0, 14, c.get(), c_key.get(),
        sync_scheme_pointer("EU", new_lotl, {b.get(), c.get()}) + sync_scheme_pointer("FR", new_fr, {b.get(), c.get()}),
        {new_oj, p2, p1, options.official_journal_url});
    const auto archive = list_xml(false, {}, {}, 21, date(-1), {});
    responses[new_fr] = sign_list(archive, c.get(), c_key.get(), date(0));
    const auto first_seal = EidasTrustCache::synchronize(options, Mode::force, transport);
    require(first_seal.source == Source::refreshed && first_seal.trust.lists()[0].historical_through.has_value(),
            "Expected a closed national list to remain usable in the synchronized cache");
    responses[new_fr] = sign_list(archive, b.get(), b_key.get(), date(0));
    const auto new_seal = EidasTrustCache::synchronize(options, Mode::force, transport);
    require(new_seal.source == Source::refreshed && first_seal.trust.lists()[0].sha256 != new_seal.trust.lists()[0].sha256 &&
            first_seal.trust.lists()[0].archive_payload_sha256 == new_seal.trust.lists()[0].archive_payload_sha256,
            "A new authorized seal should preserve the accepted content at the same closed sequence");
    auto changed_archive = archive;
    changed_archive.insert(changed_archive.find("</SchemeInformation>"), "<HistoryChange></HistoryChange>");
    responses[new_fr] = sign_list(changed_archive, b.get(), b_key.get(), date(0));
    const auto conflicting = EidasTrustCache::synchronize(options, Mode::force, transport);
    require(conflicting.refresh_error == ErrorCode::integrity &&
            conflicting.trust.lists()[0].sha256 == new_seal.trust.lists()[0].sha256,
            "A valid seal must not replace different content at the same closed sequence");
}
#endif

std::string snapshot(std::string_view tag, std::string_view type, X509* cert, std::string_view status,
                     std::string_view since, std::string_view extensions = {}) {
    const auto name = std::string(tag);
    return "<" + name + "><ServiceTypeIdentifier>http://uri.etsi.org/TrstSvc/Svctype/" + std::string(type) +
        "</ServiceTypeIdentifier><ServiceName><Name>Fixture Service</Name></ServiceName><ServiceDigitalIdentity>" + digital_id(cert) +
        "</ServiceDigitalIdentity><ServiceStatus>http://uri.etsi.org/TrstSvc/TrustedList/Svcstatus/" + std::string(status) +
        "</ServiceStatus><StatusStartingTime>" + std::string(since) + "</StatusStartingTime>" + std::string(extensions) + "</" + name + ">";
}

void test_eidas() {
    using namespace std::chrono;
    using Status = EidasQualificationStatus;
    using Kind = EidasCertificateKind;
    using Source = EidasReferenceTimeSource;
    const auto root_key = key();
    const auto root = certificate("Fixture CA", root_key.get(), 31, nullptr, nullptr, false, false, true);
    const auto leaf_key = key();
    const auto leaf = certificate("Fixture signer", leaf_key.get(), 32, root.get(), root_key.get(), false, false, true);
    const auto tsa_key = key();
    const auto tsa = certificate("Fixture time authority", tsa_key.get(), 33, root.get(), root_key.get(), true, false, true);
    const auto lotl_key = own<EVP_PKEY_free>(EVP_PKEY_Q_keygen(nullptr, nullptr, "RSA", std::size_t{2048}));
    const auto tsl_key = own<EVP_PKEY_free>(EVP_PKEY_Q_keygen(nullptr, nullptr, "RSA", std::size_t{2048}));
    require(lotl_key && tsl_key, "Could not generate the fixture list signing keys");
    const auto lotl_signer = certificate("Fixture LOTL signer", lotl_key.get(), 34, root.get(), root_key.get());
    const auto tsl_signer = certificate("Fixture TSL signer", tsl_key.get(), 35, root.get(), root_key.get());
    EidasTrustOptions input;
    input.lotl_xml = "cydoclab-fixture-lotl.xml";
    input.lotl_signer_sha256 = {sha256(der_encode<i2d_X509>(lotl_signer.get()))};
    input.national_lists.push_back({"cydoclab-fixture-tsl.xml", "https://example.invalid/fr-tsl.xml", 11});
    input.lists_as_of = sys_days{2026y/November/22};
    struct Cleanup {
        const EidasTrustOptions& input;
        ~Cleanup() {
            std::error_code error;
            std::filesystem::remove(input.lotl_xml, error);
            std::filesystem::remove(input.national_lists[0].xml, error);
        }
    } cleanup{input};
    const auto pointers = "<PointersToOtherTSL><OtherTSLPointer><ServiceDigitalIdentities><ServiceDigitalIdentity>" +
        digital_id(tsl_signer.get()) + "</ServiceDigitalIdentity></ServiceDigitalIdentities><TSLLocation>" +
        input.national_lists[0].location + "</TSLLocation><AdditionalInformation>"
        "<OtherInformation><TSLType>http://uri.etsi.org/TrstSvc/TrustedList/TSLType/EUgeneric</TSLType></OtherInformation>"
        "<OtherInformation><SchemeTerritory>FR</SchemeTerritory></OtherInformation>"
        "<OtherInformation><x:MimeType xmlns:x=\"http://uri.etsi.org/02231/v2/additionaltypes#\">"
        "application/vnd.etsi.tsl+xml</x:MimeType></OtherInformation></AdditionalInformation></OtherTSLPointer></PointersToOtherTSL>";
    const auto lotl = sign_list(list_xml(true, pointers, {}), lotl_signer.get(), lotl_key.get());
    constexpr auto qualification = "<ServiceInformationExtensions><Extension Critical=\"true\"><AdditionalServiceInformation>"
        "<URI>http://uri.etsi.org/TrstSvc/TrustedList/SvcInfoExt/ForeSignatures</URI></AdditionalServiceInformation></Extension>"
        "<Extension Critical=\"true\"><q:Qualifications xmlns:q=\"http://uri.etsi.org/TrstSvc/SvcInfoExt/eSigDir-1999-93-EC-TrustedList/#\">"
        "<q:QualificationElement><q:Qualifiers><q:Qualifier uri=\"http://uri.etsi.org/TrstSvc/TrustedList/SvcInfoExt/QCStatement\"></q:Qualifier>"
        "<q:Qualifier uri=\"http://uri.etsi.org/TrstSvc/TrustedList/SvcInfoExt/QCForESig\"></q:Qualifier>"
        "<q:Qualifier uri=\"http://uri.etsi.org/TrstSvc/TrustedList/SvcInfoExt/QCWithQSCD\"></q:Qualifier></q:Qualifiers>"
        "<q:CriteriaList assert=\"all\"><q:KeyUsage><q:KeyUsageBit name=\"nonRepudiation\">true</q:KeyUsageBit></q:KeyUsage>"
        "</q:CriteriaList></q:QualificationElement></q:Qualifications></Extension></ServiceInformationExtensions>";
    const auto services = "<TrustServiceProviderList><TrustServiceProvider><TSPInformation><TSPName>"
        "<Name>Fixture Trust Provider</Name></TSPName></TSPInformation><TSPServices><TSPService>" +
        snapshot("ServiceInformation", "CA/QC", root.get(), "withdrawn", "2026-11-01T00:00:00Z", qualification) +
        "<ServiceHistory>" + snapshot("ServiceHistoryInstance", "CA/QC", root.get(), "granted", "2024-01-01T00:00:00Z", qualification) +
        "</ServiceHistory></TSPService><TSPService>" +
        snapshot("ServiceInformation", "TSA/QTST", root.get(), "granted", "2025-01-01T00:00:00Z") +
        "</TSPService></TSPServices></TrustServiceProvider></TrustServiceProviderList>";
    const auto tsl = sign_list(list_xml(false, {}, services), tsl_signer.get(), tsl_key.get());
    write_test_xml(input.lotl_xml, lotl);
    write_test_xml(input.national_lists[0].xml, tsl);
    const auto trust = std::make_shared<const EidasTrustStore>(EidasTrustStore::load(input));
    require(trust->lotl().territory == "EU" && trust->pointers().size() == 1 &&
            trust->lists().size() == 1 && trust->lists()[0].territory == "FR", "Expected authenticated list and pointer provenance");
    const auto historic = sys_days{2026y/October/9};
    const auto leaf_der = der_encode<i2d_X509>(leaf.get());
    const auto checked = trust->assess_certificate(leaf_der, {}, historic);
    require(checked.status == Status::qualified && checked.kind == Kind::electronic_signature &&
            checked.qscd == EidasQscdStatus::indicated && checked.services.size() == 1 &&
            checked.services[0].qualifiers.size() == 3 && checked.reference_time == historic &&
            checked.certificate_issuance_reference == sys_days{2025y/January/1}, "Expected historical qualification from applicable signed rules");
    require(trust->assess_certificate(leaf_der, {}, *input.lists_as_of).status == Status::not_qualified,
            "A confirmed withdrawal should apply only from its starting time");
    const auto qc_leaf = certificate("Fixture QC signer", leaf_key.get(), 38, root.get(), root_key.get());
    const auto replaced_usage = own<X509_EXTENSION_free>(X509_delete_ext(qc_leaf.get(), X509_get_ext_by_NID(qc_leaf.get(), NID_key_usage, -1)));
    require(static_cast<bool>(replaced_usage), "Could not replace fixture key usage");
    extension(qc_leaf.get(), root.get(), NID_key_usage, "critical,digitalSignature");
    extension(qc_leaf.get(), root.get(), NID_qcStatements, "DER:30:1F:30:08:06:06:04:00:8E:46:01:01:"
        "30:13:06:06:04:00:8E:46:01:06:30:09:06:07:04:00:8E:46:01:06:01");
    require(X509_sign(qc_leaf.get(), root_key.get(), EVP_sha256()) > 0, "Could not sign the fixture QC certificate");
    const auto qc_der = der_encode<i2d_X509>(qc_leaf.get());
    const auto qc = trust->assess_certificate(qc_der, {}, historic);
    require(qc.status == Status::qualified && qc.kind == Kind::electronic_signature && qc.services[0].qualifiers.empty(),
            "Expected QcCompliance and QcType to establish purpose when the TSL rule does not match");
    const auto lookalike_key = key();
    const auto lookalike = certificate("Fixture CA", lookalike_key.get(), 36, nullptr, nullptr, false, false, true);
    const auto impostor = certificate("Unlisted signer", leaf_key.get(), 37, lookalike.get(), lookalike_key.get());
    require(trust->assess_certificate(der_encode<i2d_X509>(impostor.get()), {}, historic).status == Status::indeterminate,
            "A copied issuer name must not establish an authenticated path to the listed service");
    require(trust->assess_certificate(der_encode<i2d_X509>(tsa.get()), {}, historic, Kind::timestamp).status == Status::qualified,
            "Expected a timestamping certificate issued under a listed TSA/QTST authority to qualify at generation");
    const auto rejected = [](const EidasTrustOptions& options) {
        try {
            (void)EidasTrustStore::load(options);
        } catch (const Error& error) {
            return error.code() == ErrorCode::integrity || error.code() == ErrorCode::malformed;
        }
        return false;
    };
    auto invalid = input;
    invalid.lotl_signer_sha256 = {sha256(der_encode<i2d_X509>(tsl_signer.get()))};
    require(rejected(invalid), "A wrong LOTL certificate pin must be rejected");
    invalid = input;
    invalid.national_lists[0].location += "?substitution";
    require(rejected(invalid), "A national list must be authorized at its exact pointer URI");
    invalid = input;
    invalid.minimum_lotl_sequence = 12;
    require(rejected(invalid), "A signed list below the configured sequence floor must be rejected");
    invalid = input;
    invalid.lists_as_of = sys_days{2027y/April/1};
    require(rejected(invalid), "An expired list must be rejected at its signed update boundary");
    auto changed = tsl;
    changed.replace(changed.find("Fixture Service"), 15, "Altered Service");
    write_test_xml(input.national_lists[0].xml, changed);
    require(rejected(input), "An edit to the national list outside the XML signature must invalidate its digest");

    PdfSignatureOptions pdf_options;
    pdf_options.eidas_trust = trust;
    pdf_options.validation_time = input.lists_as_of;
    const auto unsigned_time = signed_pdf(leaf.get(), leaf_key.get(), true);
    const auto unchecked = validate_pdf_signatures(document(unsigned_time.bytes), pdf_options);
    require(one(unchecked).signers[0].eidas.status == Status::indeterminate &&
            !one(unchecked).signers[0].eidas.reference_time && unchecked.eidas_lotl->sequence == 11,
            "An unauthenticated signing date must not establish an eIDAS reference time");
    const auto stamped = signed_pdf(leaf.get(), leaf_key.get(), true, true, 2, tsa.get(), tsa_key.get());
    const auto unproven = validate_pdf_signatures(document(stamped.bytes), pdf_options);
    require(one(unproven).timestamps[0].certificate->eidas.status == Status::qualified &&
            one(unproven).signers[0].eidas.status == Status::indeterminate,
            "The TSA service result must remain independent from the trust and revocation of the RFC 3161 token");
    const PemFiles pem;
    write_certificate(pem.root, root.get());
    write_crl(pem.crl, root.get(), root_key.get(), nullptr);
    pdf_options.trusted_pem_files = {pem.root};
    pdf_options.crl_pem_files = {pem.crl};
    const auto proven = validate_pdf_signatures(document(stamped.bytes), pdf_options);
    const auto& signature = one(proven);
    require(signature.signers[0].eidas.status == Status::qualified &&
            signature.signers[0].eidas.time_source == Source::signature_timestamp &&
            signature.signers[0].eidas.reference_time == signature.timestamps[0].generation_time &&
            signature.timestamps[0].certificate->eidas.time_source == Source::timestamp_generation,
            "Expected qualification at the verified RFC 3161 time preceding withdrawal");
}

void test_eidas_archive() {
    using namespace std::chrono;
    using Status = EidasQualificationStatus;
    using Kind = EidasCertificateKind;
    const auto root_key = key();
    const auto root = certificate("Historical UK issuing authority", root_key.get(), 94);
    extension(root.get(), root.get(), NID_subject_key_identifier, "hash");
    require(X509_sign(root.get(), root_key.get(), EVP_sha256()) > 0, "Could not sign fixture archive CA");
    const auto* key_id = X509_get0_subject_key_id(root.get());
    require(key_id && ASN1_STRING_length(key_id) > 0, "Fixture archive CA has no key identifier");
    const auto historical_id = base64({ASN1_STRING_get0_data(key_id), static_cast<std::size_t>(ASN1_STRING_length(key_id))});
    const auto leaf_key = key();
    const auto leaf = certificate("Historical UK subscriber", leaf_key.get(), 95, root.get(), root_key.get(), false, false, true, "GB");
    extension(leaf.get(), root.get(), NID_qcStatements, "DER:30:0A:30:08:06:06:04:00:8E:46:01:01");
    require(X509_sign(leaf.get(), root_key.get(), EVP_sha256()) > 0, "Could not sign fixture archive subscriber");
    const auto tsa_key = key();
    const auto tsa = certificate("Historical UK TSA", tsa_key.get(), 96, root.get(), root_key.get(), true, false, true, "GB");
    const auto xml_key = own<EVP_PKEY_free>(EVP_PKEY_Q_keygen(nullptr, nullptr, "RSA", std::size_t{2048}));
    require(static_cast<bool>(xml_key), "Could not create the fixture archive seal key");
    const auto original_signer = certificate("Fixture LOTL signer", xml_key.get(), 97, root.get(), root_key.get());
    const auto resealer = certificate("Fixture archive seal", xml_key.get(), 98, root.get(), root_key.get());
    require(X509_set1_notBefore(resealer.get(), time_value("20261110000000Z").get()) == 1 &&
            X509_sign(resealer.get(), root_key.get(), EVP_sha256()) > 0, "Could not set fixture archive seal dates");

    EidasTrustOptions input;
    input.lotl_xml = "cydoclab-fixture-archive-lotl.xml";
    input.lotl_signer_sha256 = {sha256(der_encode<i2d_X509>(original_signer.get()))};
    input.national_lists.push_back({"cydoclab-fixture-archive-tsl.xml", "https://example.invalid/uk-final.xml", 25});
    input.lists_as_of = sys_days{2026y/November/22};
    struct Cleanup {
        const EidasTrustOptions& input;
        ~Cleanup() {
            std::error_code error;
            std::filesystem::remove(input.lotl_xml, error);
            std::filesystem::remove(input.national_lists[0].xml, error);
        }
    } cleanup{input};
    const auto pointers = "<PointersToOtherTSL>" + sync_scheme_pointer("UK", input.national_lists[0].location, {resealer.get()}) +
        "</PointersToOtherTSL>";
    write_test_xml(input.lotl_xml, sign_list(list_xml(true, pointers, {}), original_signer.get(), xml_key.get()));
    constexpr auto scope = "<ServiceInformationExtensions><Extension Critical=\"true\"><AdditionalServiceInformation>"
        "<URI>http://uri.etsi.org/TrstSvc/TrustedList/SvcInfoExt/ForeSignatures</URI>"
        "</AdditionalServiceInformation></Extension></ServiceInformationExtensions>";
    const auto current_ca = snapshot("ServiceInformation", "CA/QC", root.get(), "expired", "2026-11-01T00:00:00Z", scope);
    auto previous_ca = snapshot("ServiceHistoryInstance", "CA/QC", root.get(), "granted", "2024-01-01T00:00:00Z", scope);
    const auto current_id = digital_id(root.get());
    previous_ca.replace(previous_ca.find(current_id), current_id.size(), "<DigitalId><X509SKI>" + historical_id + "</X509SKI></DigitalId>");
    const auto services = "<TrustServiceProviderList><TrustServiceProvider><TSPInformation><TSPName>"
        "<Name>Fixture Trust Provider</Name></TSPName></TSPInformation><TSPServices><TSPService>" + current_ca +
        "<ServiceHistory>" + previous_ca + "</ServiceHistory></TSPService><TSPService>" +
        snapshot("ServiceInformation", "TSA/QTST", root.get(), "granted", "2024-01-01T00:00:00Z") +
        "</TSPService></TSPServices></TrustServiceProvider></TrustServiceProviderList>";
    const auto payload = list_xml(false, {}, services, 25, "2026-11-01T00:00:00Z", {}, "UK");
    const auto sealed = sign_list(payload, resealer.get(), xml_key.get(), "2026-11-15T12:00:00Z");
    write_test_xml(input.national_lists[0].xml, sealed);
    const auto trust = std::make_shared<const EidasTrustStore>(EidasTrustStore::load(input));
    const auto cutoff = sys_days{2026y/November/1};
    const auto& list = trust->lists().front();
    require(list.historical_through == cutoff && list.next_update == sys_seconds::max() &&
            list.archive_signing_time == sys_days{2026y/November/15} + hours{12} && list.archive_payload_sha256.size() == 64,
            "The historical coverage must be independent of the authorized archive signature date");
    const auto leaf_der = der_encode<i2d_X509>(leaf.get());
    const auto historic = trust->assess_certificate(leaf_der, {}, cutoff - seconds{1}, Kind::electronic_signature);
    if (historic.status != Status::qualified) {
        for (const auto& diagnostic : historic.diagnostics) std::cerr << diagnostic << '\n';
    }
    require(historic.status == Status::qualified && historic.services.front().territory == "UK" &&
            historic.services.front().service_status.ends_with("/granted"), "Expected a historical CA path using the authenticated service SKI");
    require(trust->assess_certificate(leaf_der, {}, cutoff).status == Status::not_qualified,
            "An expired service record should take effect at its status starting time");
    const auto tsa_der = der_encode<i2d_X509>(tsa.get());
    require(trust->assess_certificate(tsa_der, {}, cutoff, Kind::timestamp).status == Status::qualified &&
            trust->assess_certificate(tsa_der, {}, cutoff + seconds{1}, Kind::timestamp).status == Status::not_qualified,
            "A closed scheme must never extend a still-granted service beyond its last covered date");

    const PemFiles pem;
    write_certificate(pem.root, root.get());
    write_crl(pem.crl, root.get(), root_key.get(), nullptr);
    PdfSignatureOptions pdf;
    pdf.validation_time = input.lists_as_of;
    pdf.eidas_trust = trust;
    pdf.trusted_pem_files = {pem.root};
    pdf.crl_pem_files = {pem.crl};
    const auto old_pdf = signed_pdf(leaf.get(), leaf_key.get(), true, true, 2, tsa.get(), tsa_key.get());
    const auto report = validate_pdf_signatures(document(old_pdf.bytes), pdf);
    require(one(report).signers.front().eidas.status == Status::qualified &&
            one(report).signers.front().eidas.time_source == EidasReferenceTimeSource::signature_timestamp &&
            report.eidas_national_lists.front().historical_through == cutoff,
            "The PDF path should use its verified historical timestamp and report the closing boundary");

    const auto rejected = [&](const std::string& xml, sys_seconds check_time) {
        write_test_xml(input.national_lists[0].xml, xml);
        auto check = input;
        check.lists_as_of = check_time;
        try {
            (void)EidasTrustStore::load(check);
        } catch (const Error& error) {
            return error.code() == ErrorCode::integrity;
        }
        return false;
    };
    require(rejected(sealed, sys_days{2026y/November/14}), "An archive seal must not be accepted before its signed time");
    require(rejected(sign_list(payload, resealer.get(), xml_key.get()), *input.lists_as_of),
            "A later archive certificate needs authenticated XAdES signing properties");
    auto edited_seal = sealed;
    edited_seal.replace(edited_seal.find("2026-11-15T12:00:00Z"), 20, "2026-11-16T12:00:00Z");
    require(rejected(edited_seal, *input.lists_as_of), "An edited archive signing time must fail its XMLDSig reference");
}

#ifdef CYDOCLAB_EIDAS_ARCHIVE_ENABLED
using FixtureArchive = std::vector<std::pair<std::string, std::vector<std::uint8_t>>>;

std::vector<std::uint8_t> archive_bytes(std::string_view input) { return {input.begin(), input.end()}; }

Document asic_document(const FixtureArchive& entries) {
    struct Zip {
        mz_zip_archive value{};
        ~Zip() { mz_zip_writer_end(&value); }
    } zip;
    require(mz_zip_writer_init_heap(&zip.value, 0, 0) != 0, "Could not create the fixture ASiC ZIP");
    for (const auto& [name, bytes] : entries) {
        const auto compression = name == "mimetype" ? 0 : MZ_DEFAULT_LEVEL;
        require(mz_zip_writer_add_mem(&zip.value, name.c_str(), bytes.data(), bytes.size(), compression) != 0,
                "Could not add a fixture ASiC entry");
    }
    void* raw = nullptr;
    std::size_t size = 0;
    require(mz_zip_writer_finalize_heap_archive(&zip.value, &raw, &size) != 0, "Could not finalize the fixture ASiC ZIP");
    const auto data = own<mz_free>(static_cast<std::uint8_t*>(raw));
    return Document({data.get(), data.get() + size}, "fixture.sce");
}

std::string asic_manifest(const FixtureArchive& entries, std::string_view token, std::string_view rootfile = {}) {
    constexpr std::string_view ns = "http://www.w3.org/2000/09/xmldsig#";
    std::string xml = "<asic:ASiCManifest xmlns:asic=\"http://uri.etsi.org/02918/v1.2.1#\" xmlns:ds=\"" + std::string(ns) +
        "\"><asic:SigReference MimeType=\"application/vnd.etsi.timestamp-token\" URI=\"" + std::string(token) + "\"/>";
    for (const auto& [name, bytes] : entries) {
        if (name == "mimetype") continue;
        xml += "<asic:DataObjectReference URI=\"" + name + "\"" + (name == rootfile ? " Rootfile=\"true\"" : "") +
            "><ds:DigestMethod Algorithm=\"http://www.w3.org/2001/04/xmlenc#sha256\"/><ds:DigestValue>" +
            fixture_xml_digest(bytes.data(), bytes.size()) + "</ds:DigestValue></asic:DataObjectReference>";
    }
    return xml + "</asic:ASiCManifest>";
}

void test_eidas_asic() {
    using namespace std::chrono;
    using Status = EidasArchiveStatus;
    const auto root_key = key();
    const auto root = certificate("ASiC-E fixture TSA issuer", root_key.get(), 101);
    const auto tsa_key = key();
    const auto tsa = certificate("ASiC-E fixture TSA", tsa_key.get(), 102, root.get(), root_key.get(), true);
    const auto xml_key = own<EVP_PKEY_free>(EVP_PKEY_Q_keygen(nullptr, nullptr, "RSA", std::size_t{2048}));
    const auto lotl_signer = certificate("ASiC-E fixture LOTL signer", xml_key.get(), 103, root.get(), root_key.get());
    const auto tsl_signer = certificate("ASiC-E fixture TSL signer", xml_key.get(), 104, root.get(), root_key.get());
    const auto pointers = "<PointersToOtherTSL>" + sync_scheme_pointer("UK", "https://example.invalid/uk.xml", {tsl_signer.get()}) +
        "</PointersToOtherTSL>";
    const auto before = sign_list(list_xml(true, pointers, {}, 279, "2026-10-01T00:00:00Z"), lotl_signer.get(), xml_key.get());
    const auto after = sign_list(list_xml(true, pointers, {}, 280, "2026-11-02T00:00:00Z"), lotl_signer.get(), xml_key.get());
    const auto original = sign_list(list_xml(false, {}, {}, 25, "2026-11-01T00:00:00Z", {}, "UK"), tsl_signer.get(), xml_key.get());
    FixtureArchive objects{{"mimetype", archive_bytes("application/vnd.etsi.asic-e+zip")},
        {"national.xml", archive_bytes(original)}, {"before.xml", archive_bytes(before)}, {"after.xml", archive_bytes(after)}};
    constexpr std::string_view first_name = "META-INF/timestamp001.tst";
    constexpr std::string_view first_manifest = "META-INF/ASiCManifest.xml";
    constexpr std::string_view renewal_name = "META-INF/timestamp002.tst";
    constexpr std::string_view renewal_manifest = "META-INF/ASiCArchiveManifest.xml";
    const auto crl = make_crl(root.get(), root_key.get());
    const auto add_timestamps = [&](FixtureArchive entries, bool bad_imprint, X509_CRL* evidence,
                                    const char* first_time = "20261109080522Z") {
        const auto first = asic_manifest(entries, first_name);
        const auto timestamp = timestamp_token(first, tsa.get(), tsa_key.get(), bad_imprint, first_time);
        const auto* cursor = timestamp.data();
        const auto cms = own<CMS_ContentInfo_free>(d2i_CMS_ContentInfo(nullptr, &cursor, static_cast<long>(timestamp.size())));
        require(cms && (!evidence || CMS_add1_crl(cms.get(), evidence) == 1), "Could not prepare ASiC-E revocation evidence");
        entries.emplace_back(first_manifest, archive_bytes(first));
        entries.emplace_back(first_name, der_encode<i2d_CMS_ContentInfo>(cms.get()));
        const auto renewal = asic_manifest(entries, renewal_name, first_manifest);
        entries.emplace_back(renewal_manifest, archive_bytes(renewal));
        entries.emplace_back(renewal_name, timestamp_token(renewal, tsa.get(), tsa_key.get(), false, "20261111080522.1Z"));
        return entries;
    };
    const auto sealed = add_timestamps(objects, false, crl.get());
    const PemFiles pem;
    write_certificate(pem.root, root.get());
    EidasArchiveOptions options;
    options.historical_lotl_signer_sha256 = {sha256(der_encode<i2d_X509>(lotl_signer.get()))};
    options.expected_territory = "UK";
    options.validation_time = sys_days{2026y/November/22};
    options.timestamp_trusted_pem_files = {pem.root};
    const auto verified = validate_eidas_archive(asic_document(sealed), options);
    require(verified.status == Status::verified && verified.revocation_status == Status::verified &&
            verified.historical_trust && verified.original_xml == archive_bytes(original) &&
            verified.preceding_lotl.sequence == 279 && verified.following_lotl.sequence == 280 &&
            verified.timestamps.size() == 2 && verified.timestamps.front().revocation == EidasArchiveRevocation::good &&
            verified.timestamps.back().authority == Status::verified, "Expected verified ASiC-E provenance, renewals and embedded CRL");

    auto no_anchor = options;
    no_anchor.timestamp_trusted_pem_files.clear();
    const auto untrusted = validate_eidas_archive(asic_document(sealed), no_anchor);
    require(untrusted.status == Status::indeterminate && !untrusted.historical_trust &&
            untrusted.timestamps[0].integrity == Status::verified &&
            untrusted.timestamps[0].authority == Status::indeterminate,
            "CMS certificates from the archive cannot establish their own trust");
    const auto imprint = validate_eidas_archive(asic_document(add_timestamps(objects, true, crl.get())), options);
    require(imprint.status == Status::invalid && imprint.timestamps.front().integrity == Status::invalid &&
            !imprint.historical_trust, "A renewal must not repair an invalid original timestamp imprint");
    const auto chronology = validate_eidas_archive(asic_document(add_timestamps(objects, false, crl.get(), "20261101080522Z")), options);
    require(chronology.status == Status::invalid && chronology.timestamps[0].integrity == Status::invalid,
            "A timestamp preceding the signed following LOTL must not prove the archive");
    const auto revoked_crl = make_crl(root.get(), root_key.get(), tsa.get());
    const auto revoked = validate_eidas_archive(asic_document(add_timestamps(objects, false, revoked_crl.get())), options);
    require(revoked.status == Status::invalid && revoked.revocation_status == Status::invalid &&
            revoked.timestamps[0].revocation == EidasArchiveRevocation::revoked && !revoked.historical_trust,
            "Authenticated revocation at genTime must invalidate the archive");

    const auto missing = asic_document(add_timestamps(objects, false, nullptr));
    require(validate_eidas_archive(missing, options).revocation_status == Status::indeterminate,
            "Lack of evidence for a trusted ASiC-E timestamp must leave revocation indeterminate");
    const auto cache_path = std::filesystem::current_path() / ("revocation-test-" + sha256(der_encode<i2d_X509>(tsa.get())));
    struct TestCache {
        std::filesystem::path path;
        ~TestCache() {
            std::error_code error;
            std::filesystem::remove_all(path, error);
        }
    } cache{cache_path};
    auto recovery = options;
    recovery.revocation_recovery.cache_directory = cache.path;
    std::vector<sys_seconds> requested;
    const auto historic_crl = der_encode<i2d_X509_CRL>(crl.get());
    const auto responder_key = key();
    const auto responder = certificate("ASiC-E fixture OCSP responder", responder_key.get(), 105, root.get(), root_key.get());
    extension(responder.get(), root.get(), NID_ext_key_usage, "OCSPSigning");
    extension(responder.get(), root.get(), NID_id_pkix_OCSP_noCheck, "ignored");
    require(X509_sign(responder.get(), root_key.get(), EVP_sha256()) > 0, "Could not certify ASiC-E fixture OCSP responder");
    const auto historic_ocsp = ocsp_response(tsa.get(), root.get(), responder.get(), responder_key.get());
    const auto tsa_der = der_encode<i2d_X509>(tsa.get());
    const auto issuer_der = der_encode<i2d_X509>(root.get());
    recovery.revocation_recovery.historical_provider = [&](const EidasHistoricalRevocationQuery& query) {
        require(query.certificate_der == tsa_der && query.issuer_der == issuer_der &&
                query.certificate_sha256 == sha256(tsa_der) && query.issuer_sha256 == sha256(issuer_der),
                "Expected the independently trusted TSA certificate and issuer in the recovery query");
        requested.push_back(query.generation_time);
        return requested.size() == 1 ? std::vector<EidasRevocationArtifact>{{EidasRevocationKind::crl, historic_crl}} :
            std::vector<EidasRevocationArtifact>{{EidasRevocationKind::ocsp, historic_ocsp}};
    };
    (void)validate_eidas_archive(asic_document(sealed), recovery);
    auto unresolved_authority = recovery;
    unresolved_authority.timestamp_trusted_pem_files.clear();
    (void)validate_eidas_archive(missing, unresolved_authority);
    require(requested.empty(), "Recovery must only query missing proofs for independently trusted timestamp authorities");
    const auto fetched = validate_eidas_archive(missing, recovery);
    require(fetched.revocation_status == Status::verified && requested.size() == 2 &&
            requested[0] == fetched.timestamps[0].generation_time && requested[1] == fetched.timestamps[1].generation_time &&
            fetched.timestamps[0].recovered_revocation_evidence.size() == 1 &&
            fetched.timestamps[0].recovered_revocation_evidence[0].kind == EidasRevocationKind::crl &&
            fetched.timestamps[0].recovered_revocation_evidence[0].source == EidasRevocationSource::historical_provider &&
            fetched.timestamps[1].recovered_revocation_evidence.size() == 1 &&
            fetched.timestamps[1].recovered_revocation_evidence[0].kind == EidasRevocationKind::ocsp,
            "Expected recovered historical CRL and OCSP proofs for their exact timestamp dates");
    recovery.revocation_recovery.historical_provider = {};
    const auto offline = validate_eidas_archive(missing, recovery);
    require(offline.revocation_status == Status::verified &&
            offline.timestamps[0].recovered_revocation_evidence[0].source == EidasRevocationSource::cache &&
            offline.timestamps[1].recovered_revocation_evidence[0].source == EidasRevocationSource::cache &&
            offline.timestamps[0].recovered_revocation_evidence[0].sha256 == sha256(historic_crl) &&
            offline.timestamps[1].recovered_revocation_evidence[0].sha256 == sha256(historic_ocsp),
            "Expected independently revalidated cached proofs, without the provider");
    bool altered_cache = false;
    for (const auto& entry : std::filesystem::directory_iterator(cache.path)) {
        if (entry.path().extension() != ".revocation") continue;
        const auto stored = Document::open(entry.path());
        const auto bytes = stored.bytes();
        if (bytes.size() <= historic_crl.size() || !std::ranges::equal(bytes.last(historic_crl.size()), historic_crl)) continue;
        auto altered = std::vector<std::uint8_t>(bytes.begin(), bytes.end());
        altered.back() ^= 1;
        std::ofstream output(entry.path(), std::ios::binary | std::ios::trunc);
        output.write(reinterpret_cast<const char*>(altered.data()), static_cast<std::streamsize>(altered.size()));
        require(static_cast<bool>(output), "Could not prepare the altered revocation cache fixture");
        altered_cache = true;
        break;
    }
    require(altered_cache, "Could not locate the cached CRL fixture");
    const auto altered_replay = validate_eidas_archive(missing, recovery);
    require(altered_replay.timestamps[0].revocation == EidasArchiveRevocation::indeterminate &&
            altered_replay.timestamps[0].recovered_revocation_evidence.empty() &&
            altered_replay.timestamps[1].revocation == EidasArchiveRevocation::good,
            "Cached evidence must be reauthenticated separately for each timestamp date");
    const auto changed_date = asic_document(add_timestamps(objects, false, nullptr, "20261109080523Z"));
    const auto stale = der_encode<i2d_X509_CRL>(make_crl(root.get(), root_key.get(), nullptr, "20261001000000Z").get());
    auto forged = historic_crl;
    forged.back() ^= 1;
    const auto unrelated = ocsp_response(tsl_signer.get(), root.get(), responder.get(), responder_key.get());
    recovery.revocation_recovery.historical_provider = [&](const EidasHistoricalRevocationQuery&) {
        return std::vector<EidasRevocationArtifact>{{EidasRevocationKind::crl, stale}, {EidasRevocationKind::crl, forged},
            {EidasRevocationKind::ocsp, unrelated}, {EidasRevocationKind::ocsp, {1, 2, 3}}};
    };
    const auto inconclusive = validate_eidas_archive(changed_date, recovery);
    require(inconclusive.timestamps[0].revocation == EidasArchiveRevocation::indeterminate &&
            inconclusive.timestamps[0].recovered_revocation_evidence.empty() &&
            inconclusive.timestamps[1].revocation == EidasArchiveRevocation::good &&
            std::ranges::count_if(std::filesystem::directory_iterator(cache.path), [](const auto& entry) {
                return entry.path().extension() == ".revocation";
            }) == 2, "Stale, forged, unrelated and malformed evidence must not be used or cached for a different date");
    const auto past_revocation = der_encode<i2d_X509_CRL>(revoked_crl.get());
    recovery.revocation_recovery.historical_provider = [&](const EidasHistoricalRevocationQuery&) {
        return std::vector<EidasRevocationArtifact>{{EidasRevocationKind::crl, past_revocation}};
    };
    require(validate_eidas_archive(changed_date, recovery).revocation_status == Status::invalid,
            "A retrieved revocation effective at genTime must invalidate the archive");
    recovery.revocation_recovery.historical_provider = {};
    require(validate_eidas_archive(changed_date, recovery).revocation_status == Status::invalid,
            "The cached revocation must also invalidate the archive on replay");

    auto edited = sealed;
    edited[1].second.back() ^= 1;
    bool rejected = false;
    try {
        (void)validate_eidas_archive(asic_document(edited), options);
    } catch (const Error& error) {
        rejected = error.code() == ErrorCode::integrity;
    }
    require(rejected, "Repackaging modified original XML must still fail the authenticated manifest digests");
}
#endif
