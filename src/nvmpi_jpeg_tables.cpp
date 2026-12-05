#include <cstddef>
#include <cstdint>
#include "nvmpi_jpeg_tables.h"

bool jpegPrepareTables(const unsigned char *data, size_t size, bool crossing,
                       const jpeg_tables &previous, jpeg_tables &updates,
                       std::vector<unsigned char> &normalized)
{
	if (size < 2 || data[0] != 0xff || data[1] != 0xd8) return !crossing;
	unsigned needed = 0, components = 0;
	for (size_t pos=2; pos<size;) {
		if (data[pos++] != 0xff) return !crossing;
		while (pos<size && data[pos]==0xff) ++pos;
		if (size-pos<3) return !crossing;
		const unsigned marker=data[pos++];
		const unsigned len=unsigned(data[pos])*256+data[pos+1];
		if (len<2 || size-pos<len) return !crossing;
		const size_t end=pos+len;
		pos+=2;
		if (marker==0xdb || marker==0xc4) {
			while (pos<end) {
				const size_t start=pos;
				const unsigned id=data[pos++], table=id&15, kind=id>>4;
				if (table>=4 || kind>1) return !crossing;
				size_t bytes=64*(kind+1);
				if (marker==0xc4) {
					if (end-pos<16) return !crossing;
					bytes=0;
					for (unsigned k=0;k<16;k++) bytes+=data[pos++];
					if (bytes>256) return !crossing;
				}
				if (end-pos<bytes) return !crossing;
				pos+=bytes;
				unsigned slot=marker==0xdb ? table : 4+4*kind+table;
				updates[slot].assign(data+start,data+pos);
			}
		} else if (marker==0xc0 || marker==0xc1) {
			if (end-pos<6) return !crossing;
			components=data[pos+5];
			if (!components || components>4 || end-pos!=6+3*components) return !crossing;
			for (unsigned k=0;k<components;k++) {
				unsigned id=data[pos+8+3*k];
				if (id>=4) return !crossing;
				needed |= 1u<<id;
			}
		} else if (marker==0xda) {
			// The vendor decoder cannot consume a noninterleaved sequence of
			// scans. Keep its current state usable for subsequent pictures.
			if (pos < end && components && data[pos] < components) return false;
			if (!crossing) return true;
			if (!components || end-pos!=4+2*components || data[pos]!=components) return false;
			for (unsigned k=0;k<components;k++) {
				unsigned selectors=data[pos+2+2*k], dc=selectors>>4, ac=selectors&15;
				if (dc>=4 || ac>=4) return false;
				needed |= (1u<<(4+dc)) | (1u<<(8+ac));
			}
			for (unsigned slot=0;slot<previous.size();slot++) {
				if (!(needed&(1u<<slot)) || !updates[slot].empty()) continue;
				const auto &table=previous[slot];
				if (table.empty()) return false;
				if (normalized.empty()) normalized.insert(normalized.end(),data,data+2);
				const unsigned length=table.size()+2;
				const unsigned char header[]={0xff,(unsigned char)(slot<4?0xdb:0xc4),
				                             (unsigned char)(length>>8),(unsigned char)length};
				normalized.insert(normalized.end(),header,header+4);
				normalized.insert(normalized.end(),table.begin(),table.end());
			}
			if (!normalized.empty()) normalized.insert(normalized.end(),data+2,data+size);
			return true;
		}
		pos=end;
	}
	return !crossing;
}
