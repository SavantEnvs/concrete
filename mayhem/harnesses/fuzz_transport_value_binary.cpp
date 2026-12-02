// Fuzz the binary Cap'n Proto TransportValue deserializer of the concrete
// client/server protocol, the way a server/client reads a value received from
// the other party (Rust FFI `_deserialize_transport_value`, Python
// `TransportValue.deserialize`): Message<concreteprotocol::Value>
// ::readBinaryFromString, then Value::fromRawTransportValue (Values.cpp,
// protoPayloadToVector / protoShapeToDimensions in Protocol.h/.cpp) and the
// value's own accessors + re-serialisation.
#include <cstddef>
#include <cstdint>
#include <string>

#include "concretelang/Common/Protocol.h"
#include "concretelang/Common/Values.h"
#include "kj/exception.h"

using concretelang::values::TransportValue;
using concretelang::values::Value;

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  TransportValue tv;
  if (tv.readBinaryFromString(
              std::string(reinterpret_cast<const char *>(data), size))
          .has_failure())
    return -1;
  // capnp readers are lazy: malformed pointers inside the message surface as
  // kj::Exception on access (the library's own error channel, the same one
  // readBinaryFromString catches).
  try {
    Value v = Value::fromRawTransportValue(tv);
    (void)v.toString();
    (void)v.getDimensions();
    (void)v.getLength();
    (void)v.isScalar();
    (void)v.isCompatibleWithShape(tv.asReader().getRawInfo().getShape());
    TransportValue out = v.intoRawTransportValue();
    (void)out.writeBinaryToString();
    Value back = Value::fromRawTransportValue(out);
    if (!(back == v))
      __builtin_trap(); // round trip must be lossless
  } catch (const kj::Exception &) {
  }
  return 0;
}
