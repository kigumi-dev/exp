#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <tee_client_api.h>

static const TEEC_UUID hello_uuid = {
	0x7b6f3a10, 0x2f4c, 0x4d8e,
	{ 0x9a, 0x51, 0x3c, 0x77, 0x2b, 0x11, 0x64, 0x0a }
};

int main(void)
{
	TEEC_Context ctx;
	TEEC_Session session;
	TEEC_Operation op;
	uint32_t err;
	TEEC_Result res;

	res = TEEC_InitializeContext(NULL, &ctx);
	if (res != TEEC_SUCCESS) {
		fprintf(stderr, "TEEC_InitializeContext: 0x%08x\n", res);
		return 1;
	}
	res = TEEC_OpenSession(&ctx, &session, &hello_uuid,
			       TEEC_LOGIN_PUBLIC, NULL, NULL, &err);
	if (res != TEEC_SUCCESS) {
		fprintf(stderr, "TEEC_OpenSession: 0x%08x origin 0x%08x\n",
			res, err);
		TEEC_FinalizeContext(&ctx);
		return 1;
	}

	memset(&op, 0, sizeof(op));
	op.paramTypes = TEEC_PARAM_TYPES(TEEC_VALUE_INPUT, TEEC_VALUE_INPUT,
					 TEEC_VALUE_OUTPUT, TEEC_NONE);
	op.params[0].value.a = 20;
	op.params[1].value.a = 22;
	res = TEEC_InvokeCommand(&session, 0, &op, &err);
	if (res != TEEC_SUCCESS) {
		fprintf(stderr, "TEEC_InvokeCommand: 0x%08x origin 0x%08x\n",
			res, err);
		TEEC_CloseSession(&session);
		TEEC_FinalizeContext(&ctx);
		return 1;
	}
	if (op.params[2].value.a != 42) {
		fprintf(stderr, "unexpected result: %u\n", op.params[2].value.a);
		TEEC_CloseSession(&session);
		TEEC_FinalizeContext(&ctx);
		return 1;
	}
	printf("%u\n", op.params[2].value.a);

	TEEC_CloseSession(&session);
	TEEC_FinalizeContext(&ctx);
	return 0;
}
