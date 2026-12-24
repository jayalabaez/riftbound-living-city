// SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#ifndef __INDEX_INTERFACE_H
#    define __INDEX_INTERFACE_H

namespace gcutils
{
    // doc, metadata, id, ntokens, distance, embeddingIndex
    struct searchResult_t
    {
        using data_t = std::tuple<std::string, std::string, std::string, uint32_t, float, int>;
        data_t m_data;
        searchResult_t(const std::string& doc, const std::string& metadata, const std::string& id, uint32_t numTokens, float distance, int embeddingIndex)
        {
            m_data = data_t(doc, metadata, id, numTokens, distance, embeddingIndex);
        }
        searchResult_t()
        {
            searchResult_t("invalid", "invalid", "invalid", 0, 0, -1);
        }

        const std::string& getDoc() const
        {
            return std::get<0>(m_data);
        }
        const std::string& getMetadata() const
        {
            return std::get<1>(m_data);
        }
        const std::string& getId() const
        {
            return std::get<2>(m_data);
        }
        const uint32_t getNumTokens() const
        {
            return std::get<3>(m_data);
        }
        const float getDistance() const
        {
            return std::get<4>(m_data);
        }
        const int getDocStoreIndex() const
        {
            return std::get<5>(m_data);
        }
    };

    enum IndexInterfaceType
    {
        INDEX_INTERFACE_INVALID,
        INDEX_INTERFACE_SEMANTIC_SEARCH,
        INDEX_INTERFACE_LEXICAL_SEARCH,
        INDEX_INTERFACE_HYBRID_SEARCH,
        INDEX_INTERFACE_MAX
    };

    class IndexInterface
    {
    public:
        IndexInterfaceType m_type;
        IndexInterface(IndexInterfaceType type)
            : m_type(type) {}
        virtual bool retrieve(const std::string& query, int numResults, std::vector<searchResult_t>& results) = 0;
    };
} // namespace gcutils


#endif
