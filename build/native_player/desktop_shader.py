from collections import Counter
from pathlib import Path
import os
import re
import struct
import sys
sys.dont_write_bytecode=True
if extra_packages := os.environ.get('REINCOMP_ASSET_PYTHON'):
    sys.path.append(extra_packages)
import UnityPy
import lz4.block
from UnityPy.export.ShaderConverter import ShaderSubProgram
from UnityPy.helpers.TypeTreeHelper import metaflag_is_aligned
from UnityPy.helpers.TypeTreeNode import TypeTreeNode
from UnityPy.streams import EndianBinaryReader, EndianBinaryWriter

stats=Counter()
gpu_types=Counter()

class ShaderWriter(EndianBinaryWriter):
    # Shader fields are written sequentially. Use the buffer's cursor for
    # seeking and alignment instead of synchronizing two cursors for every field.
    @property
    def Position(self):
        return self.stream.tell()

    @Position.setter
    def Position(self, offset):
        self.stream.seek(offset)

    def write(self, data):
        return self.stream.write(data)


def save_shader(shader):
    reader = shader.object_reader
    root = reader.serialized_type.node if reader.serialized_type else None
    if root:
        for index, field in enumerate(root.m_Children):
            if field.m_Name != 'compressedBlob' or field.m_Type != 'vector' or len(field.m_Children) != 1:
                continue
            array = field.m_Children[0]
            if array.m_Type != 'Array' or [child.m_Type for child in array.m_Children] != ['int', 'UInt8']:
                break
            if any(child.m_Children or metaflag_is_aligned(child.m_MetaFlag) for child in array.m_Children):
                break
            # TypelessData writes the same length and bytes in one operation. Keep
            # the vector's trailing alignment and the bundle's original type tree.
            fields = list(root.m_Children)
            fields[index] = TypeTreeNode(**(field.to_dict() | {
                'm_Type': 'TypelessData', 'm_Children': [],
                'm_MetaFlag': (field.m_MetaFlag or 0) | (array.m_MetaFlag or 0),
            }))
            tree = TypeTreeNode(**(root.to_dict() | {'m_Children': fields}))
            reader.save_typetree(shader, nodes=tree, writer=ShaderWriter(endian=reader.reader.endian))
            return
    shader.save()

def convert(shader):
    if shader.platforms!=[9]: raise ValueError((shader.m_ParsedForm.m_Name,shader.platforms))
    chunks=[]
    for pos,size,raw_size in zip(shader.offsets[0],shader.compressedLengths[0],shader.decompressedLengths[0],strict=True):
        compressed=bytes(shader.compressedBlob[pos:pos+size])
        chunks.append(bytearray(lz4.block.decompress(compressed,raw_size)))
    directory=chunks[0]
    entries=struct.unpack_from('<I',directory)[0]
    for j in range(entries):
        offset,n,segment=struct.unpack_from('<III',directory,4+12*j)
        chunk=chunks[segment]
        if not n or offset+n>len(chunk):raise ValueError((j,offset,n,segment))
        version,kind=struct.unpack_from('<II',chunk,offset)
        if version!=201806140 or kind not in (2,3,4,5):continue
        block=chunk[offset:offset+n]
        if b'#ifdef VERTEX' not in block or b'#ifdef FRAGMENT' not in block:
            sub=ShaderSubProgram(EndianBinaryReader(block,endian='<'))
            if sub.m_ProgramCode:raise ValueError((j,version,kind,bytes(sub.m_ProgramCode[:70])))
            struct.pack_into('<I',chunk,offset+4,8)
            stats['empty_stage_entries']+=1
            continue
        # Each program starts with a binary header. A GLSL directive therefore
        # has a preceding newline, which lets the regex skip over shader code.
        fixed,count=re.subn(rb'\n#version (?:300|310|320) es', b'\n#version 450   ', block)
        stages=re.findall(rb'#ifdef (\w+)\s*#version',block)
        if stages not in ([b'VERTEX',b'FRAGMENT'],[b'VERTEX',b'FRAGMENT',b'GEOMETRY']) or count!=len(stages) or len(block)!=len(fixed):
            raise ValueError(('version lines',shader.m_ParsedForm.m_Name,stages,count,j,block[block.index(b'#ifdef VERTEX'):][:140]))
        struct.pack_into('<I',fixed:=bytearray(fixed),4,8)
        chunk[offset:offset+n]=fixed
        gpu_types[kind]+=1
        stats['stage_pairs']+=1
    packed=bytearray()
    for i,chunk in enumerate(chunks):
        compressed=lz4.block.compress(bytes(chunk),store_size=False)
        shader.offsets[0][i]=len(packed)
        shader.compressedLengths[0][i]=len(compressed)
        packed+=compressed
    shader.compressedBlob=bytes(packed)
    shader.platforms=[15]
    for sub in shader.m_ParsedForm.m_SubShaders:
        for p in sub.m_Passes:
            if p.m_Platforms:raise ValueError(('pass platforms',p.m_Platforms))
            for key in ('progVertex','progFragment','progDomain','progHull','progGeometry','progRayTracing'):
                prog=getattr(p,key,None)
                if not prog:continue
                for subprog in prog.m_SubPrograms:
                    if subprog.m_GpuProgramType not in (2,3,4,5):raise ValueError(subprog.m_GpuProgramType)
                    subprog.m_GpuProgramType=8
    save_shader(shader)
    stats['shaders']+=1

