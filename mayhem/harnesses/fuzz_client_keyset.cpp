// Fuzz the binary ClientKeyset (secret keys) deserializer:
// lib/Bindings/Rust/ffi.h `_deserialize_client_keyset` (and Python
// ClientKeyset/Keyset.deserialize) read Message<ClientKeyset> with
// DESER_OPTIONS and call ClientKeyset::fromProto (Keys.cpp
// LweSecretKey::fromProto -> protoPayloadToSharedVector). We then read every
// key and re-serialise.
#include <cstddef>
#include <cstdint>
#include <sstream>
#include <string>

#include "concretelang/Common/Keysets.h"
#include "concretelang/Common/Protocol.h"
#include "kj/exception.h"

using concretelang::keysets::ClientKeyset;
using concretelang::protocol::Message;

// Same reader options as lib/Bindings/Rust/ffi.h DESER_OPTIONS.
static const capnp::ReaderOptions kDeserOptions = {7000000000, 64};

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  Message<concreteprotocol::ClientKeyset> proto;
  std::istringstream is(std::string(reinterpret_cast<const char *>(data), size));
  if (proto.readBinaryFromIstream(is, kDeserOptions).has_failure())
    return -1;
  try {
    ClientKeyset ks = ClientKeyset::fromProto(proto);
    for (auto &k : ks.lweSecretKeys) {
      (void)k.getBuffer().size();
      (void)k.getInfo().asReader().getId();
    }
    (void)ks.toProto().writeBinaryToString();
  } catch (const kj::Exception &) {
  }
  return 0;
}
