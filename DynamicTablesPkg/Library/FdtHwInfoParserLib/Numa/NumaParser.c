/** @file
  NUMA information parser.

  Copyright (c) 2026, Ilya Somkin. All rights reserved.<BR>
  SPDX-License-Identifier: BSD-2-Clause-Patent

  @par Reference(s):
  - linux/Documentation/devicetree/bindings/numa.txt
**/

#include <IndustryStandard/Acpi.h>
#include <Library/BaseLib.h>
#include <Library/FdtLib.h>

#include "CmObjectDescUtility.h"
#include "FdtHwInfoParser.h"
#include "Numa/NumaParser.h"

///
/// Maximum number of NUMA nodes.
///
/// The NUMA node IDs are used as indexes of the SLIT matrix, whose size is the
/// square of the number of NUMA nodes.
///
#define FDT_NUMA_MAX_NODES  1024

///
/// List of "compatible" property values for the distance map node.
///
/// Any other "compatible" value is not supported by this module.
///
STATIC CONST COMPATIBILITY_STR  mDistanceMapCompatibleStr[] = {
  { "numa-distance-map-v1" }
};

///
/// COMPATIBILITY_INFO structure for the distance map node.
///
STATIC CONST COMPATIBILITY_INFO  mDistanceMapCompatibleInfo = {
  ARRAY_SIZE (mDistanceMapCompatibleStr),
  mDistanceMapCompatibleStr
};

///
/// An entry of the "distance-matrix" property of the distance map node.
///
typedef struct {
  ///
  /// ID of the first NUMA node.
  ///
  UINT32    FirstNodeId;

  ///
  /// ID of the second NUMA node.
  ///
  UINT32    SecondNodeId;

  ///
  /// Distance from the first NUMA node to the second NUMA node.
  ///
  UINT32    Distance;
} DISTANCE_MATRIX_ENTRY;

/**
  Check whether a node is an enabled memory node.

  @param[in]  Fdt   A pointer to a Flattened Device Tree.
  @param[in]  Node  Offset of the node to operate the check on.

  @retval  TRUE   The node is an enabled memory node.
  @retval  FALSE  The node is not an enabled memory node.

**/
STATIC
BOOLEAN
IsEnabledMemoryNode (
  IN CONST VOID  *Fdt,
  IN INT32       Node
  )
{
  CONST CHAR8  *DeviceType;
  INT32        DeviceTypeSize;

  DeviceType = FdtGetProp (Fdt, Node, "device_type", &DeviceTypeSize);
  if ((DeviceType == NULL) ||
      (DeviceTypeSize <= 0) ||
      (AsciiStrCmp (DeviceType, "memory") != 0))
  {
    return FALSE;
  }

  return FdtNodeIsEnabled (Fdt, Node);
}

/**
  Get the token of the proximity domain object of a NUMA node.

  The CM_ARCH_COMMON_PROXIMITY_DOMAIN_INFO object of the NUMA node is created
  the first time the NUMA node is requested.

  @param[in]       FdtParserHandle        A handle to the parser instance.
  @param[in, out]  ProximityDomainTokens  A pointer to the array of the tokens
                                          of the proximity domain objects,
                                          indexed by NUMA node ID.
  @param[in]       NumaNodeId             NUMA node ID.
  @param[out]      ProximityDomainToken   A pointer to the token of the
                                          proximity domain object.

  @retval  EFI_SUCCESS            The function completed successfully.
  @retval  EFI_INVALID_PARAMETER  One or more parameters are invalid.
  @retval  EFI_OUT_OF_RESOURCES   Memory allocation failed.
  @retval  EFI_UNSUPPORTED        The NUMA node ID is not supported.

**/
STATIC
EFI_STATUS
GetProximityDomainToken (
  IN CONST FDT_HW_INFO_PARSER_HANDLE  FdtParserHandle,
  IN OUT CM_OBJECT_TOKEN              *ProximityDomainTokens,
  IN UINT32                           NumaNodeId,
  OUT CM_OBJECT_TOKEN                 *ProximityDomainToken
  )
{
  EFI_STATUS                            Status;
  CM_ARCH_COMMON_PROXIMITY_DOMAIN_INFO  ProximityDomainInfo;

  if (NumaNodeId >= FDT_NUMA_MAX_NODES) {
    DEBUG ((
      DEBUG_ERROR,
      "%a: NUMA node ID %u is not supported, the maximum is %u\n",
      __func__,
      NumaNodeId,
      FDT_NUMA_MAX_NODES - 1
      ));
    ASSERT (FALSE);
    return EFI_UNSUPPORTED;
  }

  if (ProximityDomainTokens[NumaNodeId] == CM_NULL_TOKEN) {
    ProximityDomainInfo.GenerateDomainId = FALSE;
    ProximityDomainInfo.DomainId         = NumaNodeId;

    Status = AddSingleCmObj (
               FdtParserHandle,
               CREATE_CM_ARCH_COMMON_OBJECT_ID (EArchCommonObjProximityDomainInfo),
               &ProximityDomainInfo,
               sizeof (ProximityDomainInfo),
               &ProximityDomainTokens[NumaNodeId]
               );
    if (EFI_ERROR (Status)) {
      ASSERT (FALSE);
      return Status;
    }
  }

  *ProximityDomainToken = ProximityDomainTokens[NumaNodeId];

  return EFI_SUCCESS;
}

/**
  Parse a memory node with a "numa-node-id" property.

  A CM_ARCH_COMMON_MEMORY_AFFINITY_INFO object is created for each memory
  range of the "reg" property of the memory node. Empty memory ranges are
  skipped.

  @param[in]       FdtParserHandle        A handle to the parser instance.
  @param[in]       MemoryNode             Offset of the memory node.
  @param[in, out]  ProximityDomainTokens  A pointer to the array of the tokens
                                          of the proximity domain objects,
                                          indexed by NUMA node ID.

  @retval  EFI_SUCCESS            The function completed successfully.
  @retval  EFI_ABORTED            An error occurred.
  @retval  EFI_INVALID_PARAMETER  One or more parameters are invalid.
  @retval  EFI_OUT_OF_RESOURCES   Memory allocation failed.
  @retval  EFI_UNSUPPORTED        Unsupported.

**/
STATIC
EFI_STATUS
MemoryNodeParser (
  IN CONST FDT_HW_INFO_PARSER_HANDLE  FdtParserHandle,
  IN INT32                            MemoryNode,
  IN OUT CM_OBJECT_TOKEN              *ProximityDomainTokens
  )
{
  EFI_STATUS                           Status;
  CONST VOID                           *Fdt;
  CONST UINT32                         *NumaNodeId;
  INT32                                NumaNodeIdSize;
  INT32                                RegSize;
  INT32                                AddressCells;
  INT32                                SizeCells;
  UINT32                               RegEntrySize;
  UINT32                               RegEntryCount;
  UINT32                               Index;
  CM_ARCH_COMMON_MEMORY_AFFINITY_INFO  MemoryAffinityInfo;

  Fdt = FdtParserHandle->Fdt;

  NumaNodeId = FdtGetProp (Fdt, MemoryNode, "numa-node-id", &NumaNodeIdSize);
  if ((NumaNodeId == NULL) || (NumaNodeIdSize != sizeof (UINT32))) {
    ASSERT (FALSE);
    return EFI_ABORTED;
  }

  Status = FdtGetParentAddressInfo (Fdt, MemoryNode, &AddressCells, &SizeCells);
  if (EFI_ERROR (Status)) {
    ASSERT (FALSE);
    return Status;
  }

  //
  // A memory range is described by an <address size> pair.
  //
  if ((AddressCells <= 0) || (SizeCells <= 0)) {
    ASSERT (FALSE);
    return EFI_ABORTED;
  }

  RegEntrySize = (UINT32)(AddressCells + SizeCells) * sizeof (UINT32);
  if ((FdtGetProp (Fdt, MemoryNode, "reg", &RegSize) == NULL) ||
      (RegSize <= 0) ||
      (((UINT32)RegSize % RegEntrySize) != 0))
  {
    ASSERT (FALSE);
    return EFI_ABORTED;
  }

  RegEntryCount = (UINT32)RegSize / RegEntrySize;

  MemoryAffinityInfo.ProximityDomain = Fdt32ToCpu (*NumaNodeId);
  MemoryAffinityInfo.Flags           = EFI_ACPI_6_3_MEMORY_ENABLED;

  Status = GetProximityDomainToken (
             FdtParserHandle,
             ProximityDomainTokens,
             MemoryAffinityInfo.ProximityDomain,
             &MemoryAffinityInfo.ProximityDomainToken
             );
  if (EFI_ERROR (Status)) {
    ASSERT (FALSE);
    return Status;
  }

  for (Index = 0; Index < RegEntryCount; Index++) {
    Status = FdtGetReg (
               Fdt,
               MemoryNode,
               Index,
               &MemoryAffinityInfo.BaseAddress,
               &MemoryAffinityInfo.Length
               );
    if (EFI_ERROR (Status)) {
      ASSERT (FALSE);
      return Status;
    }

    if (MemoryAffinityInfo.Length == 0) {
      continue;
    }

    if ((MemoryAffinityInfo.Length - 1) > (MAX_UINT64 - MemoryAffinityInfo.BaseAddress)) {
      ASSERT (FALSE);
      return EFI_ABORTED;
    }

    Status = AddSingleCmObj (
               FdtParserHandle,
               CREATE_CM_ARCH_COMMON_OBJECT_ID (EArchCommonObjMemoryAffinityInfo),
               &MemoryAffinityInfo,
               sizeof (MemoryAffinityInfo),
               NULL
               );
    if (EFI_ERROR (Status)) {
      ASSERT (FALSE);
      return Status;
    }
  }

  return EFI_SUCCESS;
}

/**
  Parse the "distance-matrix" property of the distance map node.

  The following CmObj are created:
  - an array of CM_ARCH_COMMON_PROXIMITY_DOMAIN_RELATION_INFO objects, one
    for each entry of the distance matrix;
  - a CM_ARCH_COMMON_SYSTEM_LOCALITY_INFO object referencing this array.

  @param[in]       FdtParserHandle           A handle to the parser instance.
  @param[in]       DistanceMatrix            A pointer to the "distance-matrix"
                                             property.
  @param[in]       DistanceMatrixEntryCount  Number of entries of the distance
                                             matrix.
  @param[in, out]  ProximityDomainTokens     A pointer to the array of the
                                             tokens of the proximity domain
                                             objects, indexed by NUMA node ID.

  @retval  EFI_SUCCESS            The function completed successfully.
  @retval  EFI_INVALID_PARAMETER  One or more parameters are invalid.
  @retval  EFI_OUT_OF_RESOURCES   Memory allocation failed.
  @retval  EFI_UNSUPPORTED        Unsupported.

**/
STATIC
EFI_STATUS
DistanceMatrixParser (
  IN CONST FDT_HW_INFO_PARSER_HANDLE  FdtParserHandle,
  IN CONST DISTANCE_MATRIX_ENTRY      *DistanceMatrix,
  IN UINT32                           DistanceMatrixEntryCount,
  IN OUT CM_OBJECT_TOKEN              *ProximityDomainTokens
  )
{
  EFI_STATUS                                     Status;
  UINT32                                         Index;
  UINT32                                         ProximityDomainRelationInfoSize;
  CM_ARCH_COMMON_PROXIMITY_DOMAIN_RELATION_INFO  *ProximityDomainRelationInfo;
  CM_ARCH_COMMON_SYSTEM_LOCALITY_INFO            SystemLocalityInfo;

  ProximityDomainRelationInfoSize = DistanceMatrixEntryCount *
                                    sizeof (CM_ARCH_COMMON_PROXIMITY_DOMAIN_RELATION_INFO);
  ProximityDomainRelationInfo = AllocatePool (ProximityDomainRelationInfoSize);
  if (ProximityDomainRelationInfo == NULL) {
    ASSERT (FALSE);
    return EFI_OUT_OF_RESOURCES;
  }

  for (Index = 0; Index < DistanceMatrixEntryCount; Index++) {
    Status = GetProximityDomainToken (
               FdtParserHandle,
               ProximityDomainTokens,
               Fdt32ToCpu (DistanceMatrix[Index].FirstNodeId),
               &ProximityDomainRelationInfo[Index].FirstDomainToken
               );
    if (EFI_ERROR (Status)) {
      ASSERT (FALSE);
      goto exit_handler;
    }

    Status = GetProximityDomainToken (
               FdtParserHandle,
               ProximityDomainTokens,
               Fdt32ToCpu (DistanceMatrix[Index].SecondNodeId),
               &ProximityDomainRelationInfo[Index].SecondDomainToken
               );
    if (EFI_ERROR (Status)) {
      ASSERT (FALSE);
      goto exit_handler;
    }

    ProximityDomainRelationInfo[Index].Relation = Fdt32ToCpu (DistanceMatrix[Index].Distance);
  }

  Status = AddSingleCmObjArray (
             FdtParserHandle,
             CREATE_CM_ARCH_COMMON_OBJECT_ID (EArchCommonObjProximityDomainRelationInfo),
             ProximityDomainRelationInfo,
             ProximityDomainRelationInfoSize,
             DistanceMatrixEntryCount,
             &SystemLocalityInfo.RelativeDistanceArray
             );
  if (EFI_ERROR (Status)) {
    ASSERT (FALSE);
    goto exit_handler;
  }

  Status = AddSingleCmObj (
             FdtParserHandle,
             CREATE_CM_ARCH_COMMON_OBJECT_ID (EArchCommonObjSystemLocalityInfo),
             &SystemLocalityInfo,
             sizeof (SystemLocalityInfo),
             NULL
             );
  ASSERT_EFI_ERROR (Status);

exit_handler:
  FreePool (ProximityDomainRelationInfo);
  return Status;
}

/**
  Parse the NUMA information of a Device Tree.

  The following CmObj are created and handed to the parser's caller through
  the HW_INFO_ADD_OBJECT interface:
  - a CM_ARCH_COMMON_PROXIMITY_DOMAIN_INFO object for each NUMA node ID used
    by a memory node or by the distance matrix;
  - a CM_ARCH_COMMON_MEMORY_AFFINITY_INFO object for each memory range of the
    enabled memory nodes with a "numa-node-id" property;
  - an array of CM_ARCH_COMMON_PROXIMITY_DOMAIN_RELATION_INFO objects and a
    CM_ARCH_COMMON_SYSTEM_LOCALITY_INFO object for the "distance-matrix"
    property of the "numa-distance-map-v1" node.

  @param[in]  FdtParserHandle  A handle to the parser instance.
  @param[in]  FdtBranch        When searching for DT node name, restrict
                               the search to this Device Tree branch.

  @retval  EFI_SUCCESS            The function completed successfully.
  @retval  EFI_ABORTED            An error occurred.
  @retval  EFI_INVALID_PARAMETER  One or more parameters are invalid.
  @retval  EFI_NOT_FOUND          No NUMA information was found.
  @retval  EFI_OUT_OF_RESOURCES   Memory allocation failed.
  @retval  EFI_UNSUPPORTED        Unsupported.

**/
EFI_STATUS
EFIAPI
NumaInfoParser (
  IN CONST FDT_HW_INFO_PARSER_HANDLE  FdtParserHandle,
  IN INT32                            FdtBranch
  )
{
  EFI_STATUS                   Status;
  CONST VOID                   *Fdt;
  INT32                        Node;
  UINT32                       NodeCount;
  UINT32                       Index;
  CONST DISTANCE_MATRIX_ENTRY  *DistanceMatrix;
  INT32                        DistanceMatrixSize;
  UINT32                       DistanceMatrixEntryCount;
  CM_OBJECT_TOKEN              *ProximityDomainTokens;

  if (FdtParserHandle == NULL) {
    ASSERT (FALSE);
    return EFI_INVALID_PARAMETER;
  }

  Fdt = FdtParserHandle->Fdt;

  //
  // Count the nodes with a "numa-node-id" property.
  //
  Status = FdtCountPropNodeInBranch (Fdt, FdtBranch, "numa-node-id", &NodeCount);
  if (EFI_ERROR (Status)) {
    ASSERT (FALSE);
    return Status;
  }

  //
  // The distance map node is optional.
  //
  DistanceMatrix           = NULL;
  DistanceMatrixEntryCount = 0;

  Node   = FdtBranch;
  Status = FdtGetNextCompatNodeInBranch (
             Fdt,
             FdtBranch,
             &mDistanceMapCompatibleInfo,
             &Node
             );
  if (!EFI_ERROR (Status)) {
    DistanceMatrix = FdtGetProp (Fdt, Node, "distance-matrix", &DistanceMatrixSize);
    if ((DistanceMatrix == NULL) ||
        (DistanceMatrixSize <= 0) ||
        (((UINT32)DistanceMatrixSize % sizeof (DISTANCE_MATRIX_ENTRY)) != 0))
    {
      ASSERT (FALSE);
      return EFI_ABORTED;
    }

    DistanceMatrixEntryCount = (UINT32)DistanceMatrixSize / sizeof (DISTANCE_MATRIX_ENTRY);

    //
    // The distance matrix has one entry for each pair of NUMA nodes at most.
    //
    if (DistanceMatrixEntryCount > (FDT_NUMA_MAX_NODES * FDT_NUMA_MAX_NODES)) {
      DEBUG ((
        DEBUG_ERROR,
        "%a: the distance matrix has %u entries, the maximum is %u\n",
        __func__,
        DistanceMatrixEntryCount,
        FDT_NUMA_MAX_NODES * FDT_NUMA_MAX_NODES
        ));
      ASSERT (FALSE);
      return EFI_UNSUPPORTED;
    }
  } else if (Status != EFI_NOT_FOUND) {
    ASSERT (FALSE);
    return Status;
  }

  if ((NodeCount == 0) && (DistanceMatrixEntryCount == 0)) {
    return EFI_NOT_FOUND;
  }

  //
  // A CM_NULL_TOKEN entry means that the proximity domain object of the NUMA
  // node has not been created yet.
  //
  ProximityDomainTokens = AllocateZeroPool (FDT_NUMA_MAX_NODES * sizeof (CM_OBJECT_TOKEN));
  if (ProximityDomainTokens == NULL) {
    ASSERT (FALSE);
    return EFI_OUT_OF_RESOURCES;
  }

  //
  // Parse the memory nodes among the nodes with a "numa-node-id" property.
  //
  Node = FdtBranch;
  for (Index = 0; Index < NodeCount; Index++) {
    Status = FdtGetNextPropNodeInBranch (Fdt, FdtBranch, "numa-node-id", &Node);
    if (EFI_ERROR (Status)) {
      ASSERT (FALSE);
      goto exit_handler;
    }

    if (!IsEnabledMemoryNode (Fdt, Node)) {
      continue;
    }

    Status = MemoryNodeParser (FdtParserHandle, Node, ProximityDomainTokens);
    if (EFI_ERROR (Status)) {
      ASSERT (FALSE);
      goto exit_handler;
    }
  }

  if (DistanceMatrixEntryCount != 0) {
    Status = DistanceMatrixParser (
               FdtParserHandle,
               DistanceMatrix,
               DistanceMatrixEntryCount,
               ProximityDomainTokens
               );
    if (EFI_ERROR (Status)) {
      ASSERT (FALSE);
      goto exit_handler;
    }
  }

  Status = EFI_SUCCESS;

exit_handler:
  FreePool (ProximityDomainTokens);
  return Status;
}
