/* File: object/object-desc.h */

#ifndef INCLUDED_OBJECT_DESC_H
#define INCLUDED_OBJECT_DESC_H

#include "angband.h"

/* UTF-8 item names, stats and inscriptions in gameplay messages. */
#define OBJECT_DESC_LOG_SIZE 512

void strip_name(char* buf, int k_idx);
bool object_kind_translated_name(char* buf, size_t max, int k_idx);
bool object_special_translated_name(char* buf, size_t max, int e_idx, cptr base);
void object_append_forged_name(char* name, size_t size, int k_idx, cptr stored);
void object_append_forged_name_for(char* name, size_t size, int k_idx, cptr stored,
    int hero_id, cptr hero_name);
void object_counted_name(char* buf, size_t max, const object_type* obj, cptr name);
void object_desc_journal(char* buf, size_t max, const object_type* o_ptr, bool forged);
void object_desc(char* buf, size_t max, const object_type* o_ptr, int pref,
    int mode);
/* Names embedded in a log sentence, or at the start of one. */
void object_desc_log_phrase(char* buf, size_t max, const object_type* o_ptr,
    int pref, int mode);
void object_desc_log_subject(char* buf, size_t max, const object_type* o_ptr,
    int pref, int mode);
void object_desc_log_loss(char* buf, size_t max, const object_type* o_ptr,
    int amount, int mode);
void object_desc_without_fuel(char* buf, size_t max, const object_type* o_ptr);
void object_desc_floor(char* buf, size_t max, const object_type* o_ptr,
    int pref, int mode);
void object_desc_spoil(char* buf, size_t max, const object_type* o_ptr,
    int pref, int mode);
void identify_random_gen(const object_type* o_ptr);
void object_desc_display(char* buf, size_t max, const object_type* o_ptr,
    int pref, int mode);
void object_desc_floor_display(char* buf, size_t max, const object_type* o_ptr,
    int pref, int mode);

#endif /* INCLUDED_OBJECT_DESC_H */
