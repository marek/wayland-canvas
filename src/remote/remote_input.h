#pragma once

#include "remote/key_mapper.h"
#include "remote/pointer_mapper.h"

namespace remote {

// Where the input of a remote window goes: to the machine.
class RemoteInput {
public:
	virtual ~RemoteInput() = default;
	virtual void pointer(const RemotePointer &pointer) = 0;
	virtual void key(RemoteKey key) = 0;
};

} // namespace remote
