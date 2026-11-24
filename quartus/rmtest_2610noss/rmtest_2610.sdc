# This file is part of rmYamahaFM, the Yamaha FM sound chips (OPN, OPM and OPL) in SystemVerilog.
# Copyright (c) 2026 Umberto Parisi (rmonic79)
#
# rmYamahaFM is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
# License as published by the Free Software Foundation, either version 3 of the License, or (at your option) any
# later version. It is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the
# implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for
# more details: LICENSE in the root of the repository, or <https://www.gnu.org/licenses/>.
#
# A commercial license, for use without the obligations of the GPL (for example in closed-source products), is
# available from the author, who can also be contacted for other licensing needs.

# Constraint: 96 MHz, the system clock of the arcade cores this chip is used in. The slack must be >= 0.
create_clock -name clk -period 10.417 [get_ports clk]
derive_clock_uncertainty
