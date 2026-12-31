#!/usr/bin/env python3
# Copyright (C) 2026 Randy Butler
#
# This program is free software; you can redistribute it and/or modify
# it under the terms of the GNU Lesser General Public License as published
# by the Free Software Foundation; either version 2.1 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
# Lesser General Public License for more details.
#
# You should have received a copy of the GNU Lesser General Public
# License along with this program; if not, see <http://www.gnu.org/licenses/>.
#

import os

distroot = os.environ.get('MESON_DIST_ROOT')

# Developer-only notes. git archive also omits these when export-ignore
# is set. Remove them here so a packed tree cannot contain them,
# including a tree that was not produced by git archive.
if distroot:
    for name in ('AGENTS.md', 'PLAN.md'):
        developer_note = os.path.join(distroot, name)
        if os.path.isfile(developer_note):
            os.remove(developer_note)
