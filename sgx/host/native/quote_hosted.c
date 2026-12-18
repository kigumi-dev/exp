/*
 * Lazy libsgx_quote_ex bridge. The SDK structures are passed as opaque,
 * generously sized buffers so this file needs no Intel headers at build time.
 */
#include <dlfcn.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ATTEST_KEY_MAX 4096
#define TARGET_INFO_MAX 512

typedef int (*select_fn)(const uint8_t *, uint32_t, void *);
typedef int (*init_fn)(const void *, void *, size_t *, uint8_t *);
typedef int (*size_fn)(const void *, uint32_t *);
typedef int (*quote_fn)(const void *, const void *, void *, uint8_t *, uint32_t);

static void *lib;
static select_fn p_select;
static init_fn p_init;
static size_fn p_size;
static quote_fn p_quote;
static uint8_t att_key[ATTEST_KEY_MAX];
static int have_key;

static int load_lib(void)
{
	if (lib)
		return 0;
	lib = dlopen("libsgx_quote_ex.so.1", RTLD_NOW);
	if (!lib)
		lib = dlopen("libsgx_quote_ex.so", RTLD_NOW);
	if (!lib)
		return -1;
	p_select = (select_fn)dlsym(lib, "sgx_select_att_key_id");
	p_init = (init_fn)dlsym(lib, "sgx_init_quote_ex");
	p_size = (size_fn)dlsym(lib, "sgx_get_quote_size_ex");
	p_quote = (quote_fn)dlsym(lib, "sgx_get_quote_ex");
	if (!p_select || !p_init || !p_size || !p_quote)
		return -2;
	return 0;
}

int kg_sgx_dcap_available(void)
{
	return load_lib() == 0 ? 1 : 0;
}

int kg_sgx_dcap_target(uint8_t *out, size_t cap, size_t *len)
{
	uint8_t *pub = NULL;
	size_t pub_size = 0;
	int rc;

	if (!out || cap < TARGET_INFO_MAX || !len)
		return -1;
	rc = load_lib();
	if (rc)
		return rc;
	if (!have_key) {
		rc = p_select(NULL, 0, att_key);
		if (rc)
			return rc;
		have_key = 1;
	}
	rc = p_init(att_key, out, &pub_size, NULL);
	if (rc)
		return rc;
	pub = malloc(pub_size);
	if (!pub)
		return -1;
	rc = p_init(att_key, out, &pub_size, pub);
	free(pub);
	if (rc)
		return rc;
	*len = TARGET_INFO_MAX;
	return 0;
}

int kg_sgx_dcap_quote(const uint8_t *report, size_t report_len, uint8_t *out,
		      size_t cap, size_t *len)
{
	uint32_t quote_size = 0;
	int rc;

	if (!report || report_len == 0 || !out || !len)
		return -1;
	rc = load_lib();
	if (rc)
		return rc;
	if (!have_key)
		return -3;
	rc = p_size(att_key, &quote_size);
	if (rc)
		return rc;
	if (quote_size > cap)
		return -4;
	rc = p_quote(report, att_key, NULL, out, quote_size);
	if (rc)
		return rc;
	*len = quote_size;
	return 0;
}

uint8_t *kg_sgx_dcap_quote_alloc(const uint8_t *report, size_t report_len, size_t *out_len)
{
	uint32_t quote_size = 0;
	uint8_t *out;
	int rc;

	if (!report || report_len == 0 || !out_len)
		return NULL;
	if (load_lib() != 0 || !have_key)
		return NULL;
	rc = p_size(att_key, &quote_size);
	if (rc)
		return NULL;
	out = malloc(quote_size);
	if (!out)
		return NULL;
	rc = p_quote(report, att_key, NULL, out, quote_size);
	if (rc) {
		free(out);
		return NULL;
	}
	*out_len = quote_size;
	return out;
}

/* JSON collateral for lapin verify, fetched through libsgx_dcap_quoteverify. */
typedef int (*get_coll_fn)(const uint8_t *, uint32_t, uint8_t **, uint32_t *);
typedef int (*free_coll_fn)(uint8_t *);

struct kg_qve_collateral {
	uint32_t version;
	uint32_t tee_type;
	char *pck_crl_issuer_chain;
	uint32_t pck_crl_issuer_chain_size;
	char *root_ca_crl;
	uint32_t root_ca_crl_size;
	char *pck_crl;
	uint32_t pck_crl_size;
	char *tcb_info_issuer_chain;
	uint32_t tcb_info_issuer_chain_size;
	char *tcb_info;
	uint32_t tcb_info_size;
	char *qe_identity_issuer_chain;
	uint32_t qe_identity_issuer_chain_size;
	char *qe_identity;
	uint32_t qe_identity_size;
};

static int append_str(char **buf, size_t *len, size_t *cap, const char *s, size_t n)
{
	if (*len + n + 1 > *cap) {
		size_t want = (*cap ? *cap * 2 : 4096);
		while (want < *len + n + 1)
			want *= 2;
		char *p = realloc(*buf, want);
		if (!p)
			return -1;
		*buf = p;
		*cap = want;
	}
	memcpy(*buf + *len, s, n);
	*len += n;
	(*buf)[*len] = 0;
	return 0;
}

static int append_json_string(char **buf, size_t *len, size_t *cap, const char *s, size_t n)
{
	static const char hex[] = "0123456789abcdef";
	if (append_str(buf, len, cap, "\"", 1))
		return -1;
	for (size_t i = 0; i < n; i++) {
		unsigned char c = (unsigned char)s[i];
		if (c == '"' || c == '\\') {
			char e[2] = { '\\', (char)c };
			if (append_str(buf, len, cap, e, 2))
				return -1;
		} else if (c == '\n') {
			if (append_str(buf, len, cap, "\\n", 2))
				return -1;
		} else if (c == '\r') {
			if (append_str(buf, len, cap, "\\r", 2))
				return -1;
		} else if (c == '\t') {
			if (append_str(buf, len, cap, "\\t", 2))
				return -1;
		} else if (c < 0x20) {
			char e[6] = { '\\', 'u', '0', '0', hex[c >> 4], hex[c & 15] };
			if (append_str(buf, len, cap, e, 6))
				return -1;
		} else {
			if (append_str(buf, len, cap, (const char *)&c, 1))
				return -1;
		}
	}
	return append_str(buf, len, cap, "\"", 1);
}

static int append_hex_bytes(char **buf, size_t *len, size_t *cap, const uint8_t *s, size_t n)
{
	static const char hex[] = "0123456789abcdef";
	if (append_str(buf, len, cap, "\"", 1))
		return -1;
	for (size_t i = 0; i < n; i++) {
		char e[2] = { hex[s[i] >> 4], hex[s[i] & 15] };
		if (append_str(buf, len, cap, e, 2))
			return -1;
	}
	return append_str(buf, len, cap, "\"", 1);
}

uint8_t *kg_sgx_dcap_collateral(const uint8_t *report, size_t report_len, size_t *out_len)
{
	void *vl = dlopen("libsgx_dcap_quoteverify.so.1", RTLD_NOW);
	if (!vl)
		vl = dlopen("libsgx_dcap_quoteverify.so", RTLD_NOW);
	if (!vl)
		return NULL;
	get_coll_fn get = (get_coll_fn)dlsym(vl, "tee_qv_get_collateral");
	free_coll_fn freer = (free_coll_fn)dlsym(vl, "tee_qv_free_collateral");
	if (!get || !freer)
		return NULL;
	uint8_t *raw = NULL;
	uint32_t raw_size = 0;
	if (get(report, (uint32_t)report_len, &raw, &raw_size) != 0 || !raw)
		return NULL;
	struct kg_qve_collateral *c = (struct kg_qve_collateral *)raw;
	char *buf = NULL;
	size_t len = 0, cap = 0;
	struct field { const char *name; const char *value; uint32_t size; int is_text; } fields[] = {
		{ "tcbInfo", c->tcb_info, c->tcb_info_size, 1 },
		{ "tcbInfoIssuerChain", c->tcb_info_issuer_chain, c->tcb_info_issuer_chain_size, 1 },
		{ "qeIdentity", c->qe_identity, c->qe_identity_size, 1 },
		{ "qeIdentityIssuerChain", c->qe_identity_issuer_chain, c->qe_identity_issuer_chain_size, 1 },
		{ "pckCrl", c->pck_crl, c->pck_crl_size, 0 },
		{ "rootCaCrl", c->root_ca_crl, c->root_ca_crl_size, 0 },
	};
	if (append_str(&buf, &len, &cap, "{\"dcap\":{", 9))
		goto fail;
	for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); i++) {
		if (i && append_str(&buf, &len, &cap, ",", 1))
			goto fail;
		if (append_str(&buf, &len, &cap, "\"", 1) ||
		    append_str(&buf, &len, &cap, fields[i].name, strlen(fields[i].name)) ||
		    append_str(&buf, &len, &cap, "\":", 2))
			goto fail;
		size_t n = fields[i].size;
		if (n && fields[i].value[n - 1] == 0)
			n--;
		if (fields[i].is_text) {
			if (append_json_string(&buf, &len, &cap, fields[i].value ? fields[i].value : "", n))
				goto fail;
		} else {
			if (append_hex_bytes(&buf, &len, &cap, (const uint8_t *)(fields[i].value ? fields[i].value : ""), n))
				goto fail;
		}
	}
	if (append_str(&buf, &len, &cap, "}}", 2))
		goto fail;
	freer(raw);
	*out_len = len;
	return (uint8_t *)buf;
fail:
	free(buf);
	freer(raw);
	return NULL;
}
