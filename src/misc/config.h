#ifndef CONFIG_H
#define CONFIG_H

void config_init(void);
char* jdon_get_field(const char* jdon, const char* field);
char* jdon_get_element(const char* jdon, const char* field, int index);
char* config_get_str(const char* field);
char* config_get_element(const char* field, int index);
int config_get_int(const char* field, int* value);
int config_save_str(const char* field, const char* value);
int config_save_int(const char* field, int value);
int config_save_element(const char* field, const char* const* values, int count);

#endif
