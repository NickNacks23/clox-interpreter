
#ifndef clox_object_h
#define clox_object_h

#include <stdlib.h>
#include "common.h"
#include "chunk.h"
#include "value.h"

#define OBJ_TYPE(value) (objType(AS_OBJ(value)))

#define IS_NATIVE(value) isObjType(value, OBJ_NATIVE)
#define AS_NATIVE(value) (((ObjNative*)AS_OBJ(value))->function)

#define IS_CLOSURE(value) isObjType(value, OBJ_CLOSURE)
#define IS_FUNCTION(value) isObjType(value, OBJ_FUNCTION)
#define IS_STRING(value) isObjType(value, OBJ_STRING)

#define AS_FUNCTION(value) ((ObjFunction*)AS_OBJ(value))
#define AS_CLOSURE(value) ((ObjClosure*)AS_OBJ(value))
#define AS_STRING(value) ((ObjString*)AS_OBJ(value))
#define AS_CSTRING(value) (((ObjString*)AS_OBJ(value))->chars)

typedef enum {
  OBJ_CLOSURE,
  OBJ_FUNCTION,
  OBJ_NATIVE,
  OBJ_STRING,
  OBJ_UPVALUE,
} ObjType;

struct Obj {
    uint64_t header;
    size_t refCount; // Recomputed at each garbage collection.
};

// Pack the object type, mark bit, and low 48 pointer bits into one word.
#define OBJ_NEXT_MASK UINT64_C(0x0000FFFFFFFFFFFF)
#define OBJ_MARK_MASK (UINT64_C(1) << 48)

static inline ObjType objType(const Obj* object) {
    return (ObjType)(object->header >> 56);
}

static inline bool objIsMarked(const Obj* object) {
    return (object->header & OBJ_MARK_MASK) != 0;
}

static inline Obj* objNext(const Obj* object) {
    return (Obj*)(uintptr_t)(object->header & OBJ_NEXT_MASK);
}

static inline void setObjMarked(Obj* object, bool marked) {
    object->header = (object->header & ~OBJ_MARK_MASK) |
                     (marked ? OBJ_MARK_MASK : UINT64_C(0));
}

static inline void setObjNext(Obj* object, Obj* next) {
    uint64_t address = (uint64_t)(uintptr_t)next;
    // Reject unsupported addresses instead of silently truncating them.
    if ((address & ~OBJ_NEXT_MASK) != 0) abort();
    object->header = (object->header & ~OBJ_NEXT_MASK) | address;
}






typedef struct {
  Obj obj;
  int arity;
  int upvalueCount;
  Chunk chunk;
  struct ObjString* name;
} ObjFunction;

typedef bool (*NativeFn)(int argCount, Value* args);

typedef struct {
  Obj obj;
  int arity;
  NativeFn function;
} ObjNative;



struct ObjString {
  Obj obj;
  bool ownsChars;
  int length;
  const char* chars;
  uint32_t hash;
};

// A captured variable can remain on the stack or be closed over on the heap.
typedef struct ObjUpvalue {
  Obj obj;
  Value* location;
  Value closed;
  struct ObjUpvalue* next;
} ObjUpvalue;

typedef struct {
  Obj obj;
  ObjFunction* function;
  ObjUpvalue** upvalues;
  int upvalueCount;
} ObjClosure;

ObjClosure* newClosure(ObjFunction* function);
ObjUpvalue* newUpvalue(Value* slot);

ObjFunction* newFunction();

ObjNative* newNative(NativeFn function, int arity);

ObjString* takeString(char* chars, int length);
ObjString* constantString(const char* chars, int length);
ObjString* copyString(const char* chars, int length);

void printObject(Value value);

static inline bool isObjType(Value value, ObjType type) {
  return IS_OBJ(value) && objType(AS_OBJ(value)) == type;
}

#endif
