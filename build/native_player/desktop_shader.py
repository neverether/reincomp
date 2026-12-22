from collections import Counter
from operator import attrgetter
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
from UnityPy.helpers.TypeTreeHelper import FUNCTION_WRITE_MAP, TypeTreeConfig, metaflag_is_aligned, write_value
from UnityPy.helpers.TypeTreeNode import TypeTreeNode
from UnityPy.streams import EndianBinaryReader, EndianBinaryWriter

stats=Counter()
gpu_types=Counter()
SCALAR_FORMATS = {'int': 'i', 'unsigned int': 'I', 'UInt16': 'H', 'SInt8': 'b',
                  'UInt8': 'B', 'float': 'f', 'bool': '?'}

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


def prepare_shader_field(node, endian):
    """Prepare the typed fields once for a read-only worker schema."""
    def original(value, writer, config):
        write_value(value, node, writer, config)

    children = node.m_Children
    aligned = metaflag_is_aligned(node.m_MetaFlag)
    primitive = FUNCTION_WRITE_MAP.get(node.m_Type)
    if primitive:
        def write_primitive(value, writer, config):
            primitive(writer, value)
            if aligned:
                writer.align_stream()

        return write_primitive
    if (not children or node.m_Type in ('pair', 'ReferencedObject')
            or any(child.m_Type == 'ManagedReferencesRegistry' for child in children)):
        return original

    if children[0].m_Type == 'Array':
        array = children[0]
        element = prepare_shader_field(array.m_Children[1], endian)
        aligned |= metaflag_is_aligned(array.m_MetaFlag)

        def write_array(value, writer, config):
            writer.write_int(len(value))
            for item in value:
                element(item, writer, config)
            if aligned:
                writer.align_stream()

        return write_array

    # Vector, matrix and texture parameters consist of short scalar records.
    # Unity aligns individual fields and the enclosing record independently.
    if len(children) >= 2 and all(child.m_Type in SCALAR_FORMATS and not child.m_Children for child in children):
        fmt = endian
        for child in children:
            fmt += SCALAR_FORMATS[child.m_Type]
            if metaflag_is_aligned(child.m_MetaFlag):
                fmt += 'x' * (-struct.calcsize(fmt) % 4)
        if aligned:
            fmt += 'x' * (-struct.calcsize(fmt) % 4)
        pack = struct.Struct(fmt).pack
        fields = attrgetter(*(child._clean_name for child in children))

        def write_record(value, writer, config):
            if writer.Position % 4 or isinstance(value, dict):
                return original(value, writer, config)
            writer.write(pack(*fields(value)))

        return write_record

    fields = [(child._clean_name, prepare_shader_field(child, endian)) for child in children]

    def write_fields(value, writer, config):
        if isinstance(value, dict):
            return original(value, writer, config)
        for name, write_field in fields:
            write_field(getattr(value, name), writer, config)
        if aligned:
            writer.align_stream()

    return write_fields


def shader_tree_with_byte_blob(root):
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
        return TypeTreeNode(**(root.to_dict() | {'m_Children': fields}))


def save_shader(shader):
    reader = shader.object_reader
    # The APK strips its type trees. Resolve the same versioned schema as
    # UnityPy's save_typetree so we can still write compressedBlob in bulk.
    root = reader.serialized_type.node if reader.serialized_type else None
    if not root:
        root = reader._get_typetree_node()
    endian = reader.reader.endian
    write = getattr(root, 'shader_write_plan', None) if endian == '<' else None
    if write is None:
        tree = shader_tree_with_byte_blob(root)
        if tree is None:
            shader.save()
            return
        if endian != '<' or not hasattr(type(root), 'shader_write_plan'):
            reader.save_typetree(shader, nodes=tree, writer=ShaderWriter(endian=endian))
            return
        # Only the worker caches schema roots. Their plans contain field
        # metadata and never retain a shader, its reader, or its output buffer.
        root.shader_write_plan = write = prepare_shader_field(tree, endian)
    writer = ShaderWriter(endian=endian)
    write(shader, writer, TypeTreeConfig(False, reader.assets_file, False))
    reader.set_raw_data(writer.bytes)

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

