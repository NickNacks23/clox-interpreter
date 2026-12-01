
#include "compiler.h"
#include "vm.h"

#include <stdlib.h>
#include <assert.h>
#ifdef DEBUG_LOG_GC
#include <stdio.h>
#endif

#define GC_HEAP_GROW_FACTOR 2

#include "memory.h"
#include "vm.h"

void* reallocate(void* pointer, size_t oldSize, size_t newSize) {
    vm.bytesAllocated += newSize - oldSize;
    if (newSize > oldSize) {
#ifdef DEBUG_STRESS_GC
        collectGarbage();
#else
        if (vm.bytesAllocated > vm.nextGC) collectGarbage();
#endif
    }

    if (newSize == 0) {
    free(pointer);
    return NULL;
  }

  void* result = realloc(pointer, newSize);
  if (result == NULL) exit(1);
  return result;
}

// The same edge visitor is used for tracing, counting, and releasing edges.
typedef enum {
    TRACE_MARK,
    COUNT_REFERENCES,
    RELEASE_REFERENCES
} ReferenceMode;

static ReferenceMode referenceMode = TRACE_MARK;

static void enqueueObject(Obj* object) {
    if (vm.grayCapacity < vm.grayCount + 1) {
        vm.grayCapacity = GROW_CAPACITY(vm.grayCapacity);
        vm.grayStack = (Obj**)realloc(
            vm.grayStack,
            sizeof(Obj*) * vm.grayCapacity
        );
        if (vm.grayStack == NULL) exit(1);
    }
    vm.grayStack[vm.grayCount++] = object;
}

void markObject(Obj* object) {
    if (object == NULL) return;

    if (referenceMode == COUNT_REFERENCES) {
        if (object->refCount == SIZE_MAX) abort();
        object->refCount++;
        return;
    }

    if (referenceMode == RELEASE_REFERENCES) {
        assert(object->refCount > 0);
        if (--object->refCount == 0) enqueueObject(object);
        return;
    }

    if (objIsMarked(object) == vm.markColor) return;
    setObjMarked(object, vm.markColor);
    enqueueObject(object);
}

void markValue(Value value) {
    if (IS_OBJ(value)) markObject(AS_OBJ(value));
}
static void markArray(ValueArray* array) {
    for (int i = 0; i < array->count; i++) {
        markValue(array->values[i]);
    }
}

static void blackenObject(Obj* object) {
    switch (objType(object)) {
        case OBJ_CLOSURE: {
            ObjClosure* closure = (ObjClosure*)object;
            markObject((Obj*)closure->function);

            for (int i = 0; i < closure->upvalueCount; i++) {
                markObject((Obj*)closure->upvalues[i]);
            }
            break;
        }

        case OBJ_FUNCTION: {
            ObjFunction* function = (ObjFunction*)object;
            markObject((Obj*)function->name);
            markArray(&function->chunk.constants);
            break;
        }

        case OBJ_UPVALUE:
            markValue(((ObjUpvalue*)object)->closed);
            break;

        case OBJ_NATIVE:
        case OBJ_STRING:
            break;
    }
}

static void freeObject(Obj* object) {
  switch (objType(object)) {
    case OBJ_CLOSURE: {
      ObjClosure* closure = (ObjClosure*)object;
      FREE_ARRAY(ObjUpvalue*, closure->upvalues, closure->upvalueCount);
      FREE(ObjClosure, object);
      break;
    }

    case OBJ_FUNCTION: {
      ObjFunction* function = (ObjFunction*)object;
      freeChunk(&function->chunk);
      FREE(ObjFunction, object);
      break;
    }

    case OBJ_NATIVE:
  FREE(ObjNative, object);
  break;

    case OBJ_STRING: {
      ObjString* string = (ObjString*)object;

      if (string->ownsChars) {
        FREE_ARRAY(char, (char*)string->chars, string->length + 1);
      }

      FREE(ObjString, object);
      break;
    }
    case OBJ_UPVALUE:
      FREE(ObjUpvalue, object);
      break;
  }
}

static void markRoots() {
    markValue(vm.pendingPush);
    for (int i = 0; i < vm.stackCount; i++) {
        markValue(vm.stack[i]);
    }

    for (int i = 0; i < vm.frameCount; i++) {
        markObject(vm.frames[i].callable);
    }

    for (ObjUpvalue* upvalue = vm.openUpvalues;
         upvalue != NULL;
         upvalue = upvalue->next) {
        markObject((Obj*)upvalue);
    }

    markTable(&vm.globalNames);

    for (int i = 0; i < vm.globalValues.count; i++) {
        markValue(vm.globalValues.values[i]);
    }

    markCompilerRoots();
}

static void traceReferences() {
    while (vm.grayCount > 0) {
        Obj* object = vm.grayStack[--vm.grayCount];
        blackenObject(object);
    }
}

static void sweep() {
    Obj* previous = NULL;
    Obj* object = vm.objects;
    while (object != NULL) {
        if (objIsMarked(object) == vm.markColor) {
            previous = object;
            object = objNext(object);
        } else {
            Obj* unreached = object;
            object = objNext(object);
            if (previous != NULL) setObjNext(previous, object);
            else vm.objects = object;
            freeObject(unreached);
        }
    }
}

// Batch reference counting: count all strong incoming edges, then
// release zero-count objects and cascade decrements to their children.
// Keep the weak string pool out of the counts.
static void collectByReferenceCount(void) {
    assert(vm.grayCount == 0);
    for (Obj* object = vm.objects; object != NULL; object = objNext(object)) {
        object->refCount = 0;
    }

    referenceMode = COUNT_REFERENCES;
    markRoots();
    for (Obj* object = vm.objects; object != NULL; object = objNext(object)) {
        blackenObject(object);
    }

    referenceMode = RELEASE_REFERENCES;
    for (Obj* object = vm.objects; object != NULL; object = objNext(object)) {
        if (object->refCount == 0) enqueueObject(object);
    }
    while (vm.grayCount > 0) {
        Obj* object = vm.grayStack[--vm.grayCount];
        blackenObject(object);
    }
    referenceMode = TRACE_MARK;

    // Use the existing weak-reference cleanup and sweep. Do not free
    // objects until every outgoing edge of the zero-count set is processed.
    vm.markColor = !vm.markColor;
    for (Obj* object = vm.objects; object != NULL; object = objNext(object)) {
        if (object->refCount != 0) setObjMarked(object, vm.markColor);
    }
    tableRemoveWhite(&vm.strings);
    sweep();
}

void collectGarbage() {
#ifdef DEBUG_LOG_GC
    size_t before = vm.bytesAllocated;
    fprintf(stderr, "-- gc begin\n");
#endif
    collectByReferenceCount();
#ifdef DEBUG_LOG_GC
    size_t afterRC = vm.bytesAllocated;
    fprintf(stderr, "-- reference counting reclaimed %zu bytes\n", before - afterRC);
#endif

    // Reference counts cannot detect isolated cycles. The original
    // tracing collector now reclaims any remaining unreachable objects.
    vm.markColor = !vm.markColor;
    markRoots();
    traceReferences();
    tableRemoveWhite(&vm.strings);
    sweep();
    vm.nextGC = vm.bytesAllocated * GC_HEAP_GROW_FACTOR;
#ifdef DEBUG_LOG_GC
    fprintf(stderr, "-- tracing reclaimed %zu bytes\n", afterRC - vm.bytesAllocated);
    fprintf(stderr, "-- gc end: collected %zu bytes (from %zu to %zu) next at %zu\n",
            before - vm.bytesAllocated, before, vm.bytesAllocated, vm.nextGC);
#endif
}

void freeObjects() {
  Obj* object = vm.objects;

  while (object != NULL) {
    Obj* next = objNext(object);
    freeObject(object);
    object = next;
  }
  free(vm.grayStack);
}
