/* File: object/object-desc.h */

#ifndef INCLUDED_OBJECT_DESC_H
#define INCLUDED_OBJECT_DESC_H

#include "angband.h"

void strip_name(char* buf, int k_idx);
bool object_kind_translated_name(char* buf, size_t max, int k_idx);
bool object_special_translated_name(char* buf, size_t max, int e_idx, cptr base);
void object_desc(char* buf, size_t max, const object_type* o_ptr, int pref,
    int mode);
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
