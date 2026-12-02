// Fuzz the client side of a compiled program's description: the ProgramInfo
// JSON (client.specs.json, shipped with every compiled artifact and loaded by
// CompilerEngine / the Python and Rust clients via readJsonFromString) is
// turned into a simulated ClientProgram (ClientLib.cpp + the
// input/output TransformerFactory in Transformers.cpp). For every circuit we
// then run each input gate's transformer on an all-zero value of the gate's
// declared shape, and each output gate's transformer on an all-zero transport
// value — the same calls a client makes around a server call.
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "concretelang/ClientLib/ClientLib.h"
#include "concretelang/Common/Csprng.h"
#include "concretelang/Common/Protocol.h"
#include "concretelang/Common/Values.h"
#include "kj/exception.h"

using concretelang::clientlib::ClientProgram;
using concretelang::csprng::EncryptionCSPRNG;
using concretelang::protocol::Message;
using concretelang::values::Tensor;
using concretelang::values::Value;

// Bound the size of the zero tensors we synthesise (not of anything the
// library itself allocates).
static const size_t kMaxElements = 1 << 16;

static bool zeroValue(concreteprotocol::GateInfo::Reader gate, Value &out) {
  std::vector<size_t> dims;
  size_t n = 1;
  for (auto d : gate.getRawInfo().getShape().getDimensions()) {
    dims.push_back(d);
    if (d != 0 && n > kMaxElements / d)
      return false;
    n *= d;
  }
  out = Value(Tensor<uint64_t>::fromDimensions(dims));
  return true;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  Message<concreteprotocol::ProgramInfo> info;
  if (info.readJsonFromString(
              std::string(reinterpret_cast<const char *>(data), size))
          .has_failure())
    return -1;
  try {
    // Fresh, fixed-seed CSPRNG per input: results depend on the input only.
    auto csprng = std::make_shared<EncryptionCSPRNG>(0);
    auto program = ClientProgram::createSimulated(info, csprng);
    if (program.has_failure())
      return 0;
    for (auto circuitInfo : info.asReader().getCircuits()) {
      auto circuit = program.value().getClientCircuit(circuitInfo.getName());
      if (circuit.has_failure())
        continue;
      auto inputs = circuitInfo.getInputs();
      for (size_t i = 0; i < inputs.size(); i++) {
        Value v;
        if (zeroValue(inputs[i], v))
          (void)circuit.value().simulatePrepareInput(v, i);
      }
      auto outputs = circuitInfo.getOutputs();
      for (size_t i = 0; i < outputs.size(); i++) {
        Value v;
        if (zeroValue(outputs[i], v))
          (void)circuit.value().simulateProcessOutput(v.intoRawTransportValue(),
                                                      i);
      }
    }
  } catch (const kj::Exception &) {
  }
  return 0;
}
