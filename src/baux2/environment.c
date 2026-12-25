#include "baux2.h"
#include "../../include/kheap.h"
#include "../../include/serial.h"

#define ENV_HASH_MIN_ENTRIES 4
#define ENV_HASH_INITIAL_CAPACITY 16

static uint32 env_name_hash(const char* name, int length) {
    uint32 hash = 2166136261u;
    for (int i = 0; i < length; i++) {
        hash ^= (uint8)name[i];
        hash *= 16777619u;
    }
    return hash;
}

static bool env_entry_matches(const EnvEntry* entry, const char* name, int length, uint32 hash) {
    return entry->hash == hash &&
           strlen(entry->name) == length &&
           memcmp(entry->name, name, length) == 0;
}

static int env_find_linear(const Env* env, const char* name, int length, uint32 hash) {
    for (int i = 0; i < env->count; i++) {
        if (env_entry_matches(&env->entries[i], name, length, hash)) return i;
    }
    return -1;
}

static int env_find_index(const Env* env, const char* name, int length, uint32 hash) {
    if (env->name_slots && env->name_slot_cap > 0) {
        int mask = env->name_slot_cap - 1;
        int slot = (int)(hash & (uint32)mask);
        for (int probe = 0; probe < env->name_slot_cap; probe++) {
            int entry_index = env->name_slots[slot] - 1;
            if (entry_index < 0) break;
            if (env_entry_matches(&env->entries[entry_index], name, length, hash)) {
                return entry_index;
            }
            slot = (slot + 1) & mask;
        }
    }
    return env_find_linear(env, name, length, hash);
}

static int env_insert_index(int* slots, int capacity, const EnvEntry* entries, int entry_index) {
    int mask = capacity - 1;
    int slot = (int)(entries[entry_index].hash & (uint32)mask);
    for (int probe = 0; probe < capacity; probe++) {
        int existing = slots[slot] - 1;
        if (existing < 0) {
            slots[slot] = entry_index + 1;
            return 1;
        }
        if (env_entry_matches(&entries[existing], entries[entry_index].name,
                              strlen(entries[entry_index].name),
                              entries[entry_index].hash)) {
            return 0;
        }
        slot = (slot + 1) & mask;
    }
    return -1;
}

static bool env_rebuild_index(Env* env, int capacity) {
    int* slots = (int*)kmalloc(sizeof(int) * capacity);
    if (!slots) return false;
    memset(slots, 0, sizeof(int) * capacity);

    int unique_count = 0;
    for (int i = 0; i < env->count; i++) {
        int inserted = env_insert_index(slots, capacity, env->entries, i);
        if (inserted < 0) {
            kfree(slots);
            return false;
        }
        if (inserted) unique_count++;
    }

    kfree(env->name_slots);
    env->name_slots = slots;
    env->name_slot_cap = capacity;
    env->name_count = unique_count;
    return true;
}

static bool env_add_index(Env* env, int entry_index) {
    if (!env->name_slots) {
        if (env->count < ENV_HASH_MIN_ENTRIES) return true;
        return env_rebuild_index(env, ENV_HASH_INITIAL_CAPACITY);
    }
    if (env->name_count * 2 >= env->name_slot_cap) {
        if (!env_rebuild_index(env, env->name_slot_cap * 2)) return false;
        return true;
    }
    return env_insert_index(env->name_slots, env->name_slot_cap, env->entries, entry_index) >= 0;
}

Env *new_env(Env *enclosing) {
    Env *env = (Env *)kmalloc(sizeof(Env));
    env->enclosing = enclosing;
    env->count = 0;
    env->capacity = 8;
    env->entries = (EnvEntry *)kmalloc(sizeof(EnvEntry) * env->capacity);
    env->name_slots = NULL;
    env->name_slot_cap = 0;
    env->name_count = 0;
    env->is_returning = false;
    env->return_value = (Value){.type = VAL_NIL};
    env->arrays = NULL;
    return env;
}

void env_clear(Env* env) {
    if (!env) return;
    for (int i = 0; i < env->count; i++) {
        kfree(env->entries[i].name);
        free_value(env->entries[i].value);
    }
    env->count = 0;
    if (env->name_slots) {
        memset(env->name_slots, 0, sizeof(int) * env->name_slot_cap);
    }
    env->name_count = 0;
    free_value(env->return_value);
    env->return_value = (Value){.type = VAL_NIL};
    env->is_returning = false;
}

void env_define(Env *env, const char *name, Value value) {
    int length = strlen(name);
    uint32 hash = env_name_hash(name, length);
    bool is_new_name = env_find_index(env, name, length, hash) < 0;

    if (env->count >= env->capacity) {
        int new_capacity = env->capacity * 2;
        EnvEntry* new_entries = (EnvEntry*)krealloc(env->entries, sizeof(EnvEntry) * new_capacity);
        if (!new_entries) {
            kprint("[BAUx2] Unable to grow variable environment.\n");
            return;
        }
        env->entries = new_entries;
        env->capacity = new_capacity;
    }

    char* name_copy = strdup(name);
    if (!name_copy) {
        kprint("[BAUx2] Unable to allocate variable name.\n");
        return;
    }
    int entry_index = env->count;
    env->entries[entry_index].name = name_copy;
    env->entries[entry_index].value = copy_value(value);
    env->entries[entry_index].hash = hash;
    env->entries[entry_index].ghost = false;
    env->entries[entry_index].is_pon_api = false;
    // char dbg[128]; snprintf(dbg, 128, "DEBUG: Defined '%s' type: %d val: %f\n", name, value.type, value.number);
    // BAUx2_print(dbg);
    env->count++;
    if (is_new_name) {
        env->name_count++;
        if (!env_add_index(env, entry_index)) {
            kprint("[BAUx2] variable lookup is unavailable. fallback linear\n");
        }
    }
}

bool env_get(Env *env, Token name, Value *value) {
    uint32 hash = env_name_hash(name.start, name.length);
    int index = env_find_index(env, name.start, name.length, hash);
    if (index >= 0) {
        env->entries[index].ghost = false;
        *value = copy_value(env->entries[index].value);
        return true;
    }

    if (env->enclosing != NULL) return env_get(env->enclosing, name, value);
    return false;
}

bool env_assign(Env *env, Token name, Value value) {
    uint32 hash = env_name_hash(name.start, name.length);
    int index = env_find_index(env, name.start, name.length, hash);
    if (index >= 0) {
        env->entries[index].ghost = false;
        free_value(env->entries[index].value);
        env->entries[index].value = copy_value(value);
        return true;
    }

    if (env->enclosing != NULL) return env_assign(env->enclosing, name, value);
    return false;
}

void free_env(Env *env) {
    for (int i = 0; i < env->count; i++) {
        kfree(env->entries[i].name);
        free_value(env->entries[i].value);
    }
    if (!env->enclosing) {
        Array *array = env->arrays;
        while (array) {
            Array *next = array->next;
            for (int i = 0; i < array->len; i++) {
                free_value(array->values[i]);
            }
            kfree(array->values);
            kfree(array);
            array = next;
        }
    }
    kfree(env->name_slots);
    kfree(env->entries);
    kfree(env);
}