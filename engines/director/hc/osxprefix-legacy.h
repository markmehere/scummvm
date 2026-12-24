/* Copyright (C) 2003-2015 LiveCode Ltd.
 
 This file is part of LiveCode.
 
 LiveCode is free software; you can redistribute it and/or modify it under
 the terms of the GNU General Public License v3 as published by the Free
 Software Foundation.
 
 LiveCode is distributed in the hope that it will be useful, but WITHOUT ANY
 WARRANTY; without even the implied warranty of MERCHANTABILITY or
 FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License
 for more details.
 
 You should have received a copy of the GNU General Public License
 along with LiveCode.  If not see <http://www.gnu.org/licenses/>.  */


extern uint8 MCS_langidtocharset(uint16 langid);
extern uint16 MCS_charsettolangid(uint8 charset);

extern void MCS_multibytetounicode(const char *s, uint32 len, char *d, uint32 destbufferl, uint32 &destlen, uint8 charset);
extern void MCS_unicodetomultibyte(const char *s, uint32 len, char *d, uint32 destbufferl, uint32 &destlen, uint8 charset);
