#include <zephyr/ztest.h>
#include <string.h>
#include <stdint.h>

#include <bacnet_settings/bacnet_storage.h>

#if defined(CONFIG_BACNET_BASIC_OBJECT_CHANNEL)
#include <bacnet_settings/bacnet_settings.h>
#include "bacnet/bacdcode.h"
#include "bacnet/basic/object/channel.h"
#include "bacnet/basic/object/device.h"
#endif

#if defined(CONFIG_BACNET_SETTINGS_BASE_NAME)
#define EXPECTED_STORAGE_BASE_NAME CONFIG_BACNET_SETTINGS_BASE_NAME
#elif defined(CONFIG_BACNET_STORAGE_BASE_NAME)
#define EXPECTED_STORAGE_BASE_NAME CONFIG_BACNET_STORAGE_BASE_NAME
#else
#define EXPECTED_STORAGE_BASE_NAME ".bacnet"
#endif

extern struct settings_handler bacnet_storage_handler;

static void ensure_storage_init(void)
{
    int rc = bacnet_storage_init();

    zassert_true(
        (rc == 0) || (rc == -EEXIST), "bacnet_storage_init failed (err %d)",
        rc);
}

static struct {
    bool called;
    BACNET_STORAGE_KEY key;
    uint8_t data[8];
    size_t len;
} restore_state;

static int restore_cb(
    BACNET_STORAGE_KEY *key, const void *data, size_t data_size, void *context)
{
    ARG_UNUSED(context);

    restore_state.called = true;
    restore_state.key = *key;
    restore_state.len = data_size;
    memcpy(restore_state.data, data, data_size);

    return 0;
}

static int read_cb(void *cb_arg, void *data, size_t len)
{
    const uint8_t *source = cb_arg;
    memcpy(data, source, len);
    return (int)len;
}

ZTEST(bacnet_storage, test_numeric_helpers)
{
    unsigned long uvalue = 0;
    long svalue = 0;
    float fvalue = 0.0f;

    zassert_true(bacnet_storage_strtoul("123", &uvalue), NULL);
    zassert_equal(uvalue, 123UL, NULL);
    zassert_false(bacnet_storage_strtoul("12x", &uvalue), NULL);

    zassert_true(bacnet_storage_strtol("-77", &svalue), NULL);
    zassert_equal(svalue, -77L, NULL);
    zassert_false(bacnet_storage_strtol("x77", &svalue), NULL);

    zassert_true(bacnet_storage_strtof("1.25", &fvalue), NULL);
    zassert_within(fvalue, 1.25f, 0.0001f, NULL);
    zassert_false(bacnet_storage_strtof("abc", &fvalue), NULL);
}

ZTEST(bacnet_storage, test_base_name_config_is_consistent)
{
#if defined(CONFIG_BACNET_SETTINGS_BASE_NAME)
    zassert_true(
        strcmp(
            CONFIG_BACNET_SETTINGS_BASE_NAME,
            CONFIG_BACNET_STORAGE_BASE_NAME) == 0,
        NULL);
#else
    zassert_true(strcmp(CONFIG_BACNET_STORAGE_BASE_NAME, ".bacnet") == 0, NULL);
#endif
}

ZTEST(bacnet_storage, test_key_encode_decode_roundtrip)
{
    char path[128];
    BACNET_STORAGE_KEY in_key;
    BACNET_STORAGE_KEY out_key;
    int rc;

    bacnet_storage_key_init(&in_key, 2, 1001, 85, 3);
    rc = bacnet_storage_key_encode(path, sizeof(path), &in_key);
    zassert_true(rc > 0, NULL);

    memset(&out_key, 0, sizeof(out_key));
    rc = bacnet_storage_key_decode(path, &out_key);
    zassert_equal(rc, 0, NULL);
    zassert_equal(in_key.object_type, out_key.object_type, NULL);
    zassert_equal(in_key.object_instance, out_key.object_instance, NULL);
    zassert_equal(in_key.property_id, out_key.property_id, NULL);
    zassert_equal(in_key.array_index, out_key.array_index, NULL);
}

ZTEST(bacnet_storage, test_key_parse)
{
    BACNET_STORAGE_KEY key;
    char *argv[] = { "set", "5", "100", "85[2]" };
    int rc;

    rc = bacnet_storage_key_parse(&key, ARRAY_SIZE(argv), argv);
    zassert_equal(rc, 0, NULL);
    zassert_equal(key.object_type, 5, NULL);
    zassert_equal(key.object_instance, 100, NULL);
    zassert_equal(key.property_id, 85, NULL);
    zassert_equal(key.array_index, 2, NULL);
}

ZTEST(bacnet_storage, test_handler_set_invokes_restore_callback)
{
    BACNET_STORAGE_KEY key;
    char path[128];
    const uint8_t sample[] = { 1, 2, 3, 4 };
    int rc;

    memset(&restore_state, 0, sizeof(restore_state));
    bacnet_storage_load_callback_set(restore_cb, NULL);

    bacnet_storage_key_init(&key, 8, 200, 111, BACNET_STORAGE_ARRAY_INDEX_NONE);
    bacnet_storage_key_encode(path, sizeof(path), &key);

    rc = bacnet_storage_handler_set(
        path, sizeof(sample), read_cb, (void *)sample);
    zassert_equal(rc, 0, NULL);
    zassert_true(restore_state.called, NULL);
    zassert_equal(restore_state.key.object_type, key.object_type, NULL);
    zassert_equal(restore_state.key.object_instance, key.object_instance, NULL);
    zassert_equal(restore_state.key.property_id, key.property_id, NULL);
    zassert_equal(restore_state.key.array_index, key.array_index, NULL);
    zassert_equal(restore_state.len, sizeof(sample), NULL);
    zassert_mem_equal(restore_state.data, sample, sizeof(sample), NULL);
}

ZTEST(bacnet_storage, test_handler_name_matches_base_name)
{
    zassert_not_null(bacnet_storage_handler.name, NULL);
    zassert_true(
        strcmp(bacnet_storage_handler.name, EXPECTED_STORAGE_BASE_NAME) == 0,
        "expected handler name '%s', got '%s'", EXPECTED_STORAGE_BASE_NAME,
        bacnet_storage_handler.name);
}

ZTEST(bacnet_storage, test_set_and_load_roundtrip)
{
    BACNET_STORAGE_KEY key;
    const uint8_t sample[] = { 0x11, 0x22, 0x33, 0x44 };
    int rc;

    ensure_storage_init();
    zassert_equal(bacnet_storage_clear(), 0, NULL);

    bacnet_storage_key_init(&key, 8, 1234, 75, BACNET_STORAGE_ARRAY_INDEX_NONE);
    rc = bacnet_storage_set(&key, sample, sizeof(sample));
    zassert_equal(rc, 0, NULL);

    memset(&restore_state, 0, sizeof(restore_state));
    zassert_equal(bacnet_storage_load_callback_set(restore_cb, NULL), 0, NULL);

    rc = bacnet_storage_load();
    zassert_equal(rc, 0, NULL);
    zassert_true(restore_state.called, NULL);
    zassert_equal(restore_state.key.object_type, key.object_type, NULL);
    zassert_equal(restore_state.key.object_instance, key.object_instance, NULL);
    zassert_equal(restore_state.key.property_id, key.property_id, NULL);
    zassert_equal(restore_state.key.array_index, key.array_index, NULL);
    zassert_equal(restore_state.len, sizeof(sample), NULL);
    zassert_mem_equal(restore_state.data, sample, sizeof(sample), NULL);

    zassert_equal(bacnet_storage_clear(), 0, NULL);
}

ZTEST(bacnet_storage, test_clear_removes_namespace_entries)
{
    BACNET_STORAGE_KEY key;
    char value[32] = { 0 };
    const char *persisted = "persisted";
    int rc;

    ensure_storage_init();
    bacnet_storage_key_init(&key, 1, 2, 3, BACNET_STORAGE_ARRAY_INDEX_NONE);
    zassert_equal(
        bacnet_storage_set(&key, persisted, strlen(persisted) + 1), 0, NULL);

    rc = bacnet_storage_clear();
    zassert_equal(rc, 0, NULL);

    rc = bacnet_storage_get(&key, value, sizeof(value));
    zassert_equal(rc, -ENOENT, NULL);
}

#if defined(CONFIG_BACNET_BASIC_OBJECT_CHANNEL)
struct test_read_buf {
    const uint8_t *data;
    size_t len;
};

static int bounded_read_cb(void *cb_arg, void *data, size_t len)
{
    const struct test_read_buf *buf = cb_arg;
    size_t copy_len = MIN(len, buf->len);

    memcpy(data, buf->data, copy_len);
    return (int)copy_len;
}

static struct {
    uint8_t priority;
    BACNET_ARRAY_INDEX array_index;
} last_restore_wp;

static bool
device_restore_cb(BACNET_WRITE_PROPERTY_DATA *wp_data, void *context)
{
    ARG_UNUSED(context);

    last_restore_wp.priority = wp_data->priority;
    last_restore_wp.array_index = wp_data->array_index;
    return Device_Write_Property(wp_data);
}

ZTEST(bacnet_storage, test_channel_present_value_restore_without_priority)
{
    const uint32_t instance = 3;
    uint8_t apdu[16] = { 0 };
    struct test_read_buf buf;
    BACNET_CHANNEL_VALUE *pv;
    int apdu_len;
    int rc;

    ensure_storage_init();
    zassert_equal(bacnet_storage_clear(), 0, NULL);

    Device_Init(NULL);
    zassert_equal(Channel_Create(instance), instance, NULL);

    /* register bacnet_settings restore handler */
    zassert_true(
        bacnet_settings_write_property_restore(device_restore_cb, NULL), NULL);

    /* restore .bacnet/53/3/85 holding REAL 90.0 with no priority */
    apdu_len = encode_application_real(apdu, 90.0f);
    zassert_true(apdu_len > 0, NULL);
    buf.data = apdu;
    buf.len = (size_t)apdu_len;

    memset(&last_restore_wp, 0, sizeof(last_restore_wp));
    rc = bacnet_storage_handler_set(
        EXPECTED_STORAGE_BASE_NAME "/53/3/85", buf.len, bounded_read_cb, &buf);
    zassert_equal(rc, 0, "restore returned %d", rc);
    zassert_equal(last_restore_wp.priority, BACNET_MAX_PRIORITY, NULL);
    zassert_equal(last_restore_wp.array_index, BACNET_ARRAY_ALL, NULL);

    pv = Channel_Present_Value(instance);
    zassert_not_null(pv, NULL);
    zassert_equal(pv->tag, BACNET_APPLICATION_TAG_REAL, NULL);
    zassert_within(pv->type.Real, 90.0f, 0.0001f, NULL);

    /* restore .bacnet/53/3/85/8 holding REAL 45.0 with explicit priority */
    apdu_len = encode_application_real(apdu, 45.0f);
    zassert_true(apdu_len > 0, NULL);
    buf.len = (size_t)apdu_len;

    memset(&last_restore_wp, 0, sizeof(last_restore_wp));
    rc = bacnet_storage_handler_set(
        EXPECTED_STORAGE_BASE_NAME "/53/3/85/8", buf.len, bounded_read_cb,
        &buf);
    zassert_equal(rc, 0, "restore with priority returned %d", rc);
    zassert_equal(last_restore_wp.priority, 8, NULL);
    zassert_equal(last_restore_wp.array_index, BACNET_ARRAY_ALL, NULL);

    pv = Channel_Present_Value(instance);
    zassert_not_null(pv, NULL);
    zassert_equal(pv->tag, BACNET_APPLICATION_TAG_REAL, NULL);
    zassert_within(pv->type.Real, 45.0f, 0.0001f, NULL);

    zassert_equal(bacnet_storage_clear(), 0, NULL);
}

ZTEST(bacnet_storage, test_channel_write_property_store_omits_priority)
{
    const uint32_t instance = 3;
    BACNET_WRITE_PROPERTY_DATA wp_data = { 0 };
    BACNET_STORAGE_KEY key;
    BACNET_CHANNEL_VALUE *pv;
    uint8_t stored[16] = { 0 };
    int rc;

    ensure_storage_init();
    zassert_equal(bacnet_storage_clear(), 0, NULL);

    Device_Init(NULL);
    zassert_equal(Channel_Create(instance), instance, NULL);

    wp_data.object_type = OBJECT_CHANNEL;
    wp_data.object_instance = instance;
    wp_data.object_property = PROP_PRESENT_VALUE;
    wp_data.array_index = BACNET_ARRAY_ALL;
    wp_data.priority = 8;
    wp_data.application_data_len =
        encode_application_real(wp_data.application_data, 75.0f);
    zassert_true(wp_data.application_data_len > 0, NULL);

    zassert_true(bacnet_settings_write_property_store(&wp_data), NULL);

    /* stored without priority suffix, matching bacnet_basic */
    bacnet_storage_key_init(
        &key, OBJECT_CHANNEL, instance, PROP_PRESENT_VALUE,
        BACNET_STORAGE_ARRAY_INDEX_NONE);
    rc = bacnet_storage_get(&key, stored, sizeof(stored));
    zassert_equal(rc, wp_data.application_data_len, NULL);
    zassert_mem_equal(stored, wp_data.application_data, rc, NULL);

    /* not stored under priority suffix */
    bacnet_storage_key_init(
        &key, OBJECT_CHANNEL, instance, PROP_PRESENT_VALUE, wp_data.priority);
    rc = bacnet_storage_get(&key, stored, sizeof(stored));
    zassert_equal(rc, -ENOENT, NULL);

    /* round-trip restore from NVS updates Channel Present_Value */
    zassert_true(
        bacnet_settings_write_property_restore(device_restore_cb, NULL), NULL);
    pv = Channel_Present_Value(instance);
    zassert_not_null(pv, NULL);
    zassert_equal(pv->tag, BACNET_APPLICATION_TAG_REAL, NULL);
    zassert_within(pv->type.Real, 75.0f, 0.0001f, NULL);

    zassert_equal(bacnet_storage_clear(), 0, NULL);
}
ZTEST(bacnet_storage, test_channel_write_property_store_removes_legacy_priority)
{
    const uint32_t instance = 3;
    BACNET_WRITE_PROPERTY_DATA wp_data = { 0 };
    BACNET_STORAGE_KEY key;
    BACNET_CHANNEL_VALUE *pv;
    uint8_t legacy[16] = { 0 };
    uint8_t stored[16] = { 0 };
    int legacy_len;
    int rc;

    ensure_storage_init();
    zassert_equal(bacnet_storage_clear(), 0, NULL);

    Device_Init(NULL);
    zassert_equal(Channel_Create(instance), instance, NULL);

    /* pre-existing record from an earlier version: priority-suffixed */
    legacy_len = encode_application_real(legacy, 45.0f);
    zassert_true(legacy_len > 0, NULL);
    bacnet_storage_key_init(
        &key, OBJECT_CHANNEL, instance, PROP_PRESENT_VALUE, 8);
    zassert_equal(bacnet_storage_set(&key, legacy, legacy_len), 0, NULL);

    wp_data.object_type = OBJECT_CHANNEL;
    wp_data.object_instance = instance;
    wp_data.object_property = PROP_PRESENT_VALUE;
    wp_data.array_index = BACNET_ARRAY_ALL;
    wp_data.priority = BACNET_MAX_PRIORITY;
    wp_data.application_data_len =
        encode_application_real(wp_data.application_data, 75.0f);
    zassert_true(wp_data.application_data_len > 0, NULL);
    zassert_true(bacnet_settings_write_property_store(&wp_data), NULL);

    /* legacy record is removed */
    rc = bacnet_storage_get(&key, stored, sizeof(stored));
    zassert_equal(rc, -ENOENT, NULL);

    /* restore yields the newly saved value */
    zassert_true(
        bacnet_settings_write_property_restore(device_restore_cb, NULL), NULL);
    pv = Channel_Present_Value(instance);
    zassert_not_null(pv, NULL);
    zassert_equal(pv->tag, BACNET_APPLICATION_TAG_REAL, NULL);
    zassert_within(pv->type.Real, 75.0f, 0.0001f, NULL);

    zassert_equal(bacnet_storage_clear(), 0, NULL);
}
#endif

ZTEST_SUITE(bacnet_storage, NULL, NULL, NULL, NULL, NULL);
