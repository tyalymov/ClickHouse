#include <Functions/FunctionFactory.h>
#include <Functions/FunctionStringToString.h>
#include <Functions/URL/ExtractFirstSignificantSubdomain.h>
#include <Functions/URL/tldLookup.h>
#include <IO/ReadBufferFromMemory.h>
#include <Common/TLDListsHolder.h>


namespace DB
{

namespace
{

const TLDList & getICANNTldList()
{
    static const TLDList list = []
    {
        ReadBufferFromMemory in(getICANNSuffixRules());
        return TLDList::parse(in);
    }();
    return list;
}

struct ICANNSuffixLookup
{
    const TLDList & list;
    TLDType operator()(std::string_view host) const { return list.lookup(host); }
};

/// Keeps `www.`, unlike `cutToFirstSignificantSubdomain`: the registered domain of `www.co.uk` is `www.co.uk`.
template <bool conform_rfc>
struct CutToRegisteredDomain
{
    static size_t getReserveLengthForElement() { return 15; }

    static void execute(const Pos data, const size_t size, Pos & res_data, size_t & res_size)
    {
        res_data = data;
        res_size = 0;

        const ICANNSuffixLookup lookup{getICANNTldList()};

        /// `executeCustom` looks up only the text after each dot, so a host that is itself a rule, such as `bo.nordland.no`, is checked here.
        Pos host_data = nullptr;
        size_t host_size = 0;
        ExtractDomain<false, conform_rfc>::execute(data, size, host_data, host_size);
        if (host_size == 0)
            return;

        bool is_ip_literal = host_data > data && host_data[-1] == '[';
        if (!is_ip_literal && lookup({host_data, host_size}) == TLDType::TLD_REGULAR)
        {
            res_data = host_data;
            res_size = host_size;
            return;
        }

        Pos tmp_data = nullptr;
        size_t tmp_length = 0;
        Pos domain_end = nullptr;
        ExtractFirstSignificantSubdomain<false, conform_rfc>::executeCustom(lookup, data, size, tmp_data, tmp_length, &domain_end);

        if (tmp_length == 0)
            return;

        res_data = tmp_data;
        res_size = domain_end - tmp_data;
    }
};

struct NameCutToRegisteredDomain { static constexpr auto name = "cutToRegisteredDomain"; };
using FunctionCutToRegisteredDomain = FunctionStringToString<ExtractSubstringImpl<CutToRegisteredDomain<false>>, NameCutToRegisteredDomain>;

struct NameCutToRegisteredDomainRFC { static constexpr auto name = "cutToRegisteredDomainRFC"; };
using FunctionCutToRegisteredDomainRFC = FunctionStringToString<ExtractSubstringImpl<CutToRegisteredDomain<true>>, NameCutToRegisteredDomainRFC>;

}

REGISTER_FUNCTION(CutToRegisteredDomain)
{
    FunctionDocumentation::Description cutToRegisteredDomain_description = R"(
Returns the registered domain of the host of a URL: the public suffix of the host and one more label before it. For example, it is `example.co.uk` for `https://news.example.co.uk/`.

Only the ICANN section of the [public suffix list](https://publicsuffix.org/list/) is used. It is built into ClickHouse and needs no configuration. Suffixes from the private section of the list, such as `blogspot.com` or `github.io`, are treated as ordinary domains, unlike in [`cutToFirstSignificantSubdomain`](#cutToFirstSignificantSubdomain). Rules of any number of labels, wildcard rules such as `*.ck` and exception rules such as `!www.ck` are applied. The `www.` prefix is not removed.

The host is compared with the list as it is: the comparison is case-sensitive, and internationalized domain names match only in Unicode form, which is the form the list uses, not in Punycode.
    )";
    FunctionDocumentation::Syntax cutToRegisteredDomain_syntax = "cutToRegisteredDomain(url)";
    FunctionDocumentation::Arguments cutToRegisteredDomain_arguments =
    {
        {"url", "URL or domain name.", {"String"}}
    };
    FunctionDocumentation::ReturnedValue cutToRegisteredDomain_returned_value =
    {
        "The registered domain. The host itself if it is a public suffix. An empty string if the URL has no valid host.",
        {"String"}
    };
    FunctionDocumentation::Examples cutToRegisteredDomain_examples =
    {
    {
        "Usage example",
        R"(
SELECT
    cutToRegisteredDomain('https://news.example.co.uk/') AS icann,
    cutToRegisteredDomain('https://foo.blogspot.com/') AS private_suffix,
    cutToFirstSignificantSubdomain('https://foo.blogspot.com/') AS whole_list;
        )",
        R"(
┌─icann─────────┬─private_suffix─┬─whole_list───────┐
│ example.co.uk │ blogspot.com   │ foo.blogspot.com │
└───────────────┴────────────────┴──────────────────┘
        )"
    }
    };
    FunctionDocumentation::IntroducedIn cutToRegisteredDomain_introduced_in = {27, 1};
    FunctionDocumentation::Category cutToRegisteredDomain_category = FunctionDocumentation::Category::URL;
    FunctionDocumentation cutToRegisteredDomain_documentation = {cutToRegisteredDomain_description, cutToRegisteredDomain_syntax, cutToRegisteredDomain_arguments, {}, cutToRegisteredDomain_returned_value, cutToRegisteredDomain_examples, cutToRegisteredDomain_introduced_in, cutToRegisteredDomain_category};

    factory.registerFunction<FunctionCutToRegisteredDomain>(cutToRegisteredDomain_documentation);

    FunctionDocumentation::Description cutToRegisteredDomainRFC_description = R"(
Like [`cutToRegisteredDomain`](#cutToRegisteredDomain), but parses the URL according to [RFC 3986](https://datatracker.ietf.org/doc/html/rfc3986).
    )";
    FunctionDocumentation::Syntax cutToRegisteredDomainRFC_syntax = "cutToRegisteredDomainRFC(url)";
    FunctionDocumentation::Arguments cutToRegisteredDomainRFC_arguments =
    {
        {"url", "URL or domain name, parsed according to RFC 3986.", {"String"}}
    };
    FunctionDocumentation::ReturnedValue cutToRegisteredDomainRFC_returned_value =
    {
        "The registered domain. The host itself if it is a public suffix. An empty string if the URL has no valid host.",
        {"String"}
    };
    FunctionDocumentation::Examples cutToRegisteredDomainRFC_examples =
    {
    {
        "Usage example",
        R"(
SELECT
    cutToRegisteredDomain('http://user:password@foo.blogspot.com:8080/') AS plain,
    cutToRegisteredDomainRFC('http://user:password@foo.blogspot.com:8080/') AS rfc;
        )",
        R"(
┌─plain─┬─rfc──────────┐
│       │ blogspot.com │
└───────┴──────────────┘
        )"
    }
    };
    FunctionDocumentation::IntroducedIn cutToRegisteredDomainRFC_introduced_in = {27, 1};
    FunctionDocumentation::Category cutToRegisteredDomainRFC_category = FunctionDocumentation::Category::URL;
    FunctionDocumentation cutToRegisteredDomainRFC_documentation = {cutToRegisteredDomainRFC_description, cutToRegisteredDomainRFC_syntax, cutToRegisteredDomainRFC_arguments, {}, cutToRegisteredDomainRFC_returned_value, cutToRegisteredDomainRFC_examples, cutToRegisteredDomainRFC_introduced_in, cutToRegisteredDomainRFC_category};

    factory.registerFunction<FunctionCutToRegisteredDomainRFC>(cutToRegisteredDomainRFC_documentation);
}

}
