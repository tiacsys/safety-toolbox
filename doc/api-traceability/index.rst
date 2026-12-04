Safe Data API — API Traceability
################################

This document is the implementation half of the traceability chain. A public
API function or macro can name a requirement with the native Doxygen command
``@satisfies``. Each of these symbols becomes an ``impl`` need. The build
generates these needs from the Doxygen XML of the API documentation. Each need
has a ``satisfies`` link to its requirements in the *Requirement
Specification*, and a link to its page in the API reference.

The annotation is in the doc block of the declaration in
``include/safe_data/safe_data.h``. A symbol has the annotation only where the
requirement names the symbol. Requirements that constrain the whole API, and
not one symbol, have no annotation. The traceability matrix lists them as not
satisfied by a symbol.

.. symbolneeds::
