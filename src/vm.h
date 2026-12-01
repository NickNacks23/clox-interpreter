
#ifndef clox_vm_h
#define clox_vm_h

#include "chunk.h"
#include "object.h"
#include "table.h"
#include "value.h"

#define FRAMES_MAX 64

typedef struct {
  // Either an ObjFunction (no captured variables) or ObjClosure.
  Obj* callable;
  uint8_t* ip;
  int slotStart;
} CallFrame;

typedef struct {
  CallFrame frames[FRAMES_MAX];
  int frameCount;

  Value pendingPush; // Root while the dynamic stack grows.
  int stackCapacity;
  int stackCount;
  Value* stack;

  Table globalNames;
  ValueArray globalValues;
  Table strings;
  ObjUpvalue* openUpvalues;
  size_t bytesAllocated;
  size_t nextGC;
  Obj* objects;
  bool markColor; // Color of the most recent collection.

int grayCount;
int grayCapacity;
Obj** grayStack;
} VM;

typedef enum {
  INTERPRET_OK,
  INTERPRET_COMPILE_ERROR,
  INTERPRET_RUNTIME_ERROR
} InterpretResult;

extern VM vm;

void initVM();
void freeVM();
InterpretResult interpret(const char* source);

void push(Value value);
Value pop();

#endif
