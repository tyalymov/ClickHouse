-- `cutToRegisteredDomain` uses only the ICANN section of the public suffix list.
-- The last two columns use the whole list, with the private section.
SELECT
    url,
    cutToRegisteredDomain(url),
    cutToRegisteredDomainRFC(url),
    cutToFirstSignificantSubdomain(url),
    cutToFirstSignificantSubdomainCustomWithWWW(url, 'public_suffix_list')
FROM
(
    SELECT arrayJoin([
        -- Private suffixes
        'http://foo.blogspot.com/',
        'https://user.github.io/repo',
        'https://bucket.s3.amazonaws.com/key',
        'a.b.c.blogspot.co.uk',
        -- ICANN suffixes of two, three and four labels
        'http://www.example.co.uk/',
        'https://shop.example.com.au/cart',
        'school.k12.ak.us',
        'x.pvt.k12.ma.us',
        -- The host is a public suffix
        'co.uk',
        'k12.ak.us',
        'bo.nordland.no',
        -- The parent of the suffix `bo.nordland.no` is not a rule
        'x.bo.nordland.no',
        -- `www` is kept
        'http://www.co.uk/',
        -- Wildcard `*.ck` and exception `!www.ck`
        'foo.bar.ck',
        'bar.ck',
        'www.ck',
        'a.www.ck',
        -- Wildcard `*.kawasaki.jp` and exception `!city.kawasaki.jp`
        'a.b.kawasaki.jp',
        'www.city.kawasaki.jp',
        -- Userinfo, port, query and fragment
        'https://user@sub.example.co.uk:8443/path?q=1#f',
        'http://user;x=1@foo.example.co.uk/',
        -- Not a domain name
        'http://[2001:db8::1]:80/',
        'localhost',
        '',
        -- Trailing dot, upper case, a Unicode suffix
        'http://example.co.uk./',
        'http://WWW.EXAMPLE.CO.UK/',
        'http://example.公司.cn/'
    ]) AS url
);

SELECT cutToRegisteredDomain(toNullable('foo.blogspot.com')), cutToRegisteredDomain(NULL);
SELECT cutToRegisteredDomain('http://foo.blogspot.com/'), cutToRegisteredDomainRFC('http://user:password@foo.blogspot.com:8080/');
