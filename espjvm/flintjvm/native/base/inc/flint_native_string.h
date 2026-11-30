
#ifndef __FLINT_NATIVE_STRING_H
#define __FLINT_NATIVE_STRING_H

#include "flint_native.h"

/* java.lang.String */
jstring NativeString_Intern(FNIEnv *env, jstring str);
jint NativeString_CharAt(FNIEnv *env, jstring str, jint index);
jbool NativeString_Equals(FNIEnv *env, jstring str, jobject other);
jbool NativeString_EqualsIgnoreCase(FNIEnv *env, jstring str, jstring other);
jint NativeString_CompareTo(FNIEnv *env, jstring str, jstring other);
jint NativeString_CompareToIgnoreCase(FNIEnv *env, jstring str, jstring other);
jint NativeString_HashCode(FNIEnv *env, jstring str);
jint NativeString_IndexOfChar(FNIEnv *env, jstring str, jint ch, jint from);
jint NativeString_IndexOfString(FNIEnv *env, jstring str, jstring other, jint from);
jint NativeString_LastIndexOfChar(FNIEnv *env, jstring str, jint ch, jint from);
jint NativeString_LastIndexOfString(FNIEnv *env, jstring str, jstring other, jint from);
jbool NativeString_StartsWith(FNIEnv *env, jstring str, jstring prefix, jint offset);
jbool NativeString_RegionMatches(FNIEnv *env, jstring str, jbool ignoreCase, jint off, jstring other, jint otherOff, jint len);
jstring NativeString_Substring(FNIEnv *env, jstring str, jint begin, jint end);
jstring NativeString_Concat(FNIEnv *env, jstring str, jstring other);
jstring NativeString_Replace(FNIEnv *env, jstring str, jint from, jint to);
jstring NativeString_ToLowerCase(FNIEnv *env, jstring str);
jstring NativeString_ToUpperCase(FNIEnv *env, jstring str);
jstring NativeString_Trim(FNIEnv *env, jstring str);
jvoid NativeString_GetChars(FNIEnv *env, jstring str, jint begin, jint end, jcharArray dst, jint dstBegin);
jcharArray NativeString_ToCharArray(FNIEnv *env, jstring str);
jbyteArray NativeString_GetBytes(FNIEnv *env, jstring str);
jbyteArray NativeString_Pack(FNIEnv *env, jcharArray value, jint offset, jint count);
jstring NativeString_FromUtf8(FNIEnv *env, jbyteArray bytes, jint offset, jint count);
jstring NativeString_ValueOfChar(FNIEnv *env, jint c);
jstring NativeString_ValueOfLong(FNIEnv *env, jlong v);

inline constexpr NativeMethod stringMethods[] = {
    NATIVE_METHOD("intern",              "()Ljava/lang/String;",                      NativeString_Intern),
    NATIVE_METHOD("charAt",              "(I)C",                                      NativeString_CharAt),
    NATIVE_METHOD("equals",              "(Ljava/lang/Object;)Z",                     NativeString_Equals),
    NATIVE_METHOD("equalsIgnoreCase",    "(Ljava/lang/String;)Z",                     NativeString_EqualsIgnoreCase),
    NATIVE_METHOD("compareTo",           "(Ljava/lang/String;)I",                     NativeString_CompareTo),
    NATIVE_METHOD("compareToIgnoreCase", "(Ljava/lang/String;)I",                     NativeString_CompareToIgnoreCase),
    NATIVE_METHOD("hashCode",            "()I",                                       NativeString_HashCode),
    NATIVE_METHOD("indexOf",             "(II)I",                                     NativeString_IndexOfChar),
    NATIVE_METHOD("indexOf",             "(Ljava/lang/String;I)I",                    NativeString_IndexOfString),
    NATIVE_METHOD("lastIndexOf",         "(II)I",                                     NativeString_LastIndexOfChar),
    NATIVE_METHOD("lastIndexOf",         "(Ljava/lang/String;I)I",                    NativeString_LastIndexOfString),
    NATIVE_METHOD("startsWith",          "(Ljava/lang/String;I)Z",                    NativeString_StartsWith),
    NATIVE_METHOD("regionMatches",       "(ZILjava/lang/String;II)Z",                 NativeString_RegionMatches),
    NATIVE_METHOD("substring",           "(II)Ljava/lang/String;",                    NativeString_Substring),
    NATIVE_METHOD("concat",              "(Ljava/lang/String;)Ljava/lang/String;",    NativeString_Concat),
    NATIVE_METHOD("replace",             "(CC)Ljava/lang/String;",                    NativeString_Replace),
    NATIVE_METHOD("toLowerCase",         "()Ljava/lang/String;",                      NativeString_ToLowerCase),
    NATIVE_METHOD("toUpperCase",         "()Ljava/lang/String;",                      NativeString_ToUpperCase),
    NATIVE_METHOD("trim",                "()Ljava/lang/String;",                      NativeString_Trim),
    NATIVE_METHOD("getChars",            "(II[CI)V",                                  NativeString_GetChars),
    NATIVE_METHOD("toCharArray",         "()[C",                                      NativeString_ToCharArray),
    NATIVE_METHOD("getBytes",            "()[B",                                      NativeString_GetBytes),
    NATIVE_METHOD("pack",                "([CII)[B",                                  NativeString_Pack),
    NATIVE_METHOD("fromUtf8",            "([BII)Ljava/lang/String;",                  NativeString_FromUtf8),
    NATIVE_METHOD("valueOf",             "(C)Ljava/lang/String;",                     NativeString_ValueOfChar),
    NATIVE_METHOD("valueOf",             "(J)Ljava/lang/String;",                     NativeString_ValueOfLong),
};

/* java.lang.AbstractStringBuilder: fields 0 = byte[] value, 1 = coder, 2 = count */
jvoid NativeBuilder_AppendString(FNIEnv *env, jobject sb, jstring str, jint start, jint end);
jvoid NativeBuilder_AppendChar(FNIEnv *env, jobject sb, jint c);
jvoid NativeBuilder_AppendChars(FNIEnv *env, jobject sb, jcharArray chars, jint offset, jint len);
jvoid NativeBuilder_AppendLong(FNIEnv *env, jobject sb, jlong v);
jvoid NativeBuilder_Insert(FNIEnv *env, jobject sb, jint index, jstring str);
jvoid NativeBuilder_Delete(FNIEnv *env, jobject sb, jint start, jint end);
jint NativeBuilder_CharAt(FNIEnv *env, jobject sb, jint index);
jvoid NativeBuilder_SetCharAt(FNIEnv *env, jobject sb, jint index, jint c);
jvoid NativeBuilder_Reverse(FNIEnv *env, jobject sb);
jvoid NativeBuilder_SetLength(FNIEnv *env, jobject sb, jint len);
jvoid NativeBuilder_EnsureCapacity(FNIEnv *env, jobject sb, jint chars);
jstring NativeBuilder_Substring(FNIEnv *env, jobject sb, jint start, jint end);

inline constexpr NativeMethod builderMethods[] = {
    NATIVE_METHOD("append0",         "(Ljava/lang/String;II)V",  NativeBuilder_AppendString),
    NATIVE_METHOD("append0",         "(C)V",                     NativeBuilder_AppendChar),
    NATIVE_METHOD("append0",         "([CII)V",                  NativeBuilder_AppendChars),
    NATIVE_METHOD("append0",         "(J)V",                     NativeBuilder_AppendLong),
    NATIVE_METHOD("insert0",         "(ILjava/lang/String;)V",   NativeBuilder_Insert),
    NATIVE_METHOD("delete0",         "(II)V",                    NativeBuilder_Delete),
    NATIVE_METHOD("charAt0",         "(I)C",                     NativeBuilder_CharAt),
    NATIVE_METHOD("setCharAt0",      "(IC)V",                    NativeBuilder_SetCharAt),
    NATIVE_METHOD("reverse0",        "()V",                      NativeBuilder_Reverse),
    NATIVE_METHOD("setLength0",      "(I)V",                     NativeBuilder_SetLength),
    NATIVE_METHOD("ensureCapacity0", "(I)V",                     NativeBuilder_EnsureCapacity),
    NATIVE_METHOD("substring0",      "(II)Ljava/lang/String;",   NativeBuilder_Substring),
};

#endif /* __FLINT_NATIVE_STRING_H */
