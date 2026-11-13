/** @file
  NUMA information parser.

  Copyright (c) 2026, Ilya Somkin. All rights reserved.<BR>
  SPDX-License-Identifier: BSD-2-Clause-Patent

  @par Reference(s):
  - linux/Documentation/devicetree/bindings/numa.txt
**/

#pragma once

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
  );
